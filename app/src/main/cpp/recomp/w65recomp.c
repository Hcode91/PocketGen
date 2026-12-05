// PocketGen 65C816 static recompiler. See w65recomp.h.
#include "w65recomp.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "w65_ops.inc"

const char pg_w65_prelude[] =
    "void pg_fallback(w65* z);\n"
    "int pg_bank(w65* z);\n"
    "void pg_take_interrupts(w65* z);\n";

// ---------------------------------------------------------------------------
// String builder

typedef struct {
    char *buf;
    size_t len, cap;
    int failed;
} sb;

static void sb_grow(sb *s, size_t need) {
    if (s->failed || s->len + need + 1 <= s->cap) return;
    size_t cap = s->cap ? s->cap : 1 << 16;
    while (cap < s->len + need + 1) cap *= 2;
    char *n = (char *)realloc(s->buf, cap);
    if (!n) { s->failed = 1; return; }
    s->buf = n;
    s->cap = cap;
}
static void sb_put(sb *s, const char *str) {
    size_t n = strlen(str);
    sb_grow(s, n);
    if (s->failed) return;
    memcpy(s->buf + s->len, str, n);
    s->len += n;
    s->buf[s->len] = 0;
}
static void sb_printf(sb *s, const char *fmt, ...) {
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < 0) { s->failed = 1; return; }
    if ((size_t)n < sizeof tmp) { sb_put(s, tmp); return; }
    sb_grow(s, (size_t)n);
    if (s->failed) return;
    va_start(ap, fmt);
    vsnprintf(s->buf + s->len, (size_t)n + 1, fmt, ap);
    va_end(ap);
    s->len += (size_t)n;
}

// ---------------------------------------------------------------------------
// Key set (open addressing)

typedef struct {
    uint32_t *slots;  // key + 1, 0 = empty
    int cap, count;
} keyset;

static int ks_init(keyset *k, int cap) {
    k->cap = cap;
    k->count = 0;
    k->slots = (uint32_t *)calloc((size_t)cap, sizeof(uint32_t));
    return k->slots != NULL;
}
static int ks_has(const keyset *k, uint32_t key) {
    uint32_t h = (key * 2654435761u) & (uint32_t)(k->cap - 1);
    while (k->slots[h]) {
        if (k->slots[h] == key + 1) return 1;
        h = (h + 1) & (uint32_t)(k->cap - 1);
    }
    return 0;
}
static int ks_add(keyset *k, uint32_t key) {
    if (k->count * 2 >= k->cap) return 0;
    uint32_t h = (key * 2654435761u) & (uint32_t)(k->cap - 1);
    while (k->slots[h]) {
        if (k->slots[h] == key + 1) return 0;
        h = (h + 1) & (uint32_t)(k->cap - 1);
    }
    k->slots[h] = key + 1;
    k->count++;
    return 1;
}

// ---------------------------------------------------------------------------
// Decoding

enum { F_SEQ, F_JUMP, F_CJUMP, F_CALL, F_DYN, F_STORE, F_REP, F_SEP, F_END };
enum { T_NONE, T_ABS, T_REL8, T_REL16, T_LONG, T_SELF };

typedef struct {
    uint32_t key;
    int mx, bank, len;
    uint16_t pc, next;
    uint8_t o[4];
    const pg_w65_op *h;
    int has_target;
    uint32_t target;   // key of the jump target
    int next_mx;
} insn;

static int decode(const pg_w65_config *cfg, uint32_t key, insn *in) {
    memset(in, 0, sizeof *in);
    in->key = key;
    in->mx = (int)(key >> 24) & 3;
    in->bank = (int)(key >> 16) & 0xFF;
    in->pc = (uint16_t)key;
    uint32_t base = (uint32_t)in->bank << 16;
    int b0 = cfg->fetch(cfg->user, base | in->pc);
    if (b0 < 0) return 0;
    in->o[0] = (uint8_t)b0;
    in->h = &pg_w65_ops[in->mx * 256 + b0];
    in->len = in->h->len;
    if ((uint32_t)in->pc + (uint32_t)in->len > 0x10000) return 0;  // would wrap in the bank
    for (int i = 1; i < in->len; i++) {
        int b = cfg->fetch(cfg->user, base | (uint16_t)(in->pc + i));
        if (b < 0) return 0;
        in->o[i] = (uint8_t)b;
    }
    in->next = (uint16_t)(in->pc + in->len);
    in->next_mx = in->mx;
    if (in->h->flow == F_REP) in->next_mx = in->mx & ~((in->o[1] >> 4) & 3);
    if (in->h->flow == F_SEP) in->next_mx = in->mx | ((in->o[1] >> 4) & 3);
    uint32_t mxk = (uint32_t)in->mx << 24;
    uint16_t w1 = (uint16_t)(in->o[1] | in->o[2] << 8);
    switch (in->h->target) {
    case T_ABS: in->has_target = 1; in->target = mxk | base | w1; break;
    case T_REL8: in->has_target = 1; in->target = mxk | base | (uint16_t)(in->next + (int8_t)in->o[1]); break;
    case T_REL16: in->has_target = 1; in->target = mxk | base | (uint16_t)(in->next + w1); break;
    case T_LONG: in->has_target = 1; in->target = mxk | (uint32_t)in->o[3] << 16 | w1; break;
    case T_SELF: in->has_target = 1; in->target = key; break;
    }
    return 1;
}

static uint32_t next_key(const insn *in) { return (uint32_t)in->next_mx << 24 | (uint32_t)in->bank << 16 | in->next; }

// ---------------------------------------------------------------------------
// Emitting

static void emit_body(sb *s, const insn *in) {
    const char *b = in->h->body;
    while (*b) {
        if (*b != '@') { char c[2] = {*b++, 0}; sb_put(s, c); continue; }
#define TOK(t) (!strncmp(b, t, sizeof(t) - 1) ? (b += sizeof(t) - 1, 1) : 0)
        if (TOK("@B1")) sb_printf(s, "0x%XU", in->o[1]);
        else if (TOK("@B2")) sb_printf(s, "0x%XU", in->o[2]);
        else if (TOK("@W1")) sb_printf(s, "(uint16_t)0x%XU", (unsigned)(in->o[1] | in->o[2] << 8));
        else if (TOK("@L1")) sb_printf(s, "0x%XU", (unsigned)(in->o[1] | in->o[2] << 8 | in->o[3] << 16));
        else if (TOK("@PC")) sb_printf(s, "(uint16_t)0x%XU", in->pc);
        else if (TOK("@NEXT")) sb_printf(s, "(uint16_t)0x%XU", in->next);
        else { s->failed = 1; return; }
#undef TOK
    }
}

static void emit_goto(sb *s, const keyset *done, uint32_t key) {
    if (ks_has(done, key))
        sb_printf(s, "{ if (z->cyc < until) goto L_%07X; return; }", (unsigned)key);
    else
        sb_put(s, "continue;");
}

int pg_w65_recompile(const pg_w65_config *cfg, pg_recomp_result *out) {
    memset(out, 0, sizeof *out);
    keyset done, queued;
    if (!ks_init(&done, 1 << 20)) return 1;
    if (!ks_init(&queued, 1 << 20)) { free(done.slots); return 1; }
    int wcap = 1 << 16, wn = 0, ocap = 1 << 19, on = 0;
    uint32_t *work = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)wcap);
    uint32_t *order = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)ocap);
    if (!work || !order) { free(work); free(order); free(done.slots); free(queued.slots); return 1; }
#define PUSH(k) do { uint32_t k_ = (k); if (ks_add(&queued, k_)) { if (wn == wcap) { wcap *= 2; uint32_t *nw = (uint32_t *)realloc(work, sizeof(uint32_t) * (size_t)wcap); if (!nw) break; work = nw; } work[wn++] = k_; } } while (0)
    for (int i = 0; i < cfg->entry_count; i++) PUSH(cfg->entries[i]);
    while (wn && on < ocap) {
        uint32_t k = work[--wn];
        insn in;
        if (!decode(cfg, k, &in)) continue;
        ks_add(&done, k);
        order[on++] = k;
        switch (in.h->flow) {
        case F_SEQ: case F_STORE: case F_REP: case F_SEP: PUSH(next_key(&in)); break;
        case F_JUMP: PUSH(in.target); break;
        case F_CJUMP: case F_CALL: PUSH(in.target); PUSH(next_key(&in)); break;
        case F_DYN: PUSH(next_key(&in)); break;  // returns and indirect calls come back here
        case F_END: break;
        }
    }
#undef PUSH
    free(work);
    free(queued.slots);

    sb s = {0};
    sb_put(&s, "void pg_run(w65* const z, unsigned long until) {\n");
    sb_put(&s, "  for (;;) {\n");
    sb_put(&s, "    if (z->cyc >= until) return;\n");
    sb_put(&s, "    if (z->stopped) { z->cyc = until; return; }\n");
    sb_put(&s, "    if (z->waiting) { if (!(z->nmi || z->irq)) { z->cyc = until; return; } z->waiting = 0; }\n");
    sb_put(&s, "    if (w65_irq_ready(z)) { pg_take_interrupts(z); continue; }\n");
    sb_put(&s, "    if (z->e) { pg_fallback(z); continue; }\n");
    sb_put(&s, "    switch ((uint32_t)((z->p >> 4) & 3) << 24 | (uint32_t)z->pbr << 16 | z->pc) {\n");
    for (int i = 0; i < on; i++) sb_printf(&s, "    case 0x%07XU: goto L_%07X;\n", (unsigned)order[i], (unsigned)order[i]);
    sb_put(&s, "    default: pg_fallback(z); continue;\n    }\n");
    for (int i = 0; i < on; i++) {
        insn in;
        decode(cfg, order[i], &in);
        sb_printf(&s, "  L_%07X:\n", (unsigned)order[i]);
        if (cfg->check_every_instruction) sb_printf(&s, "    if (z->cyc >= until) { z->pc = 0x%XU; return; }\n", (unsigned)in.pc);
        sb_printf(&s, "    z->pc = 0x%XU; WF(z, 0x%X, %d);\n    { ", (unsigned)in.next, in.bank, in.len);
        emit_body(&s, &in);
        sb_put(&s, " }\n    ");
        switch (in.h->flow) {
        case F_SEQ: case F_SEP: emit_goto(&s, &done, next_key(&in)); break;
        case F_STORE: case F_REP:
            // a store or an unmasking can make an interrupt due
            sb_put(&s, "if (w65_irq_ready(z)) continue; ");
            emit_goto(&s, &done, next_key(&in));
            break;
        case F_JUMP: emit_goto(&s, &done, in.target); break;
        case F_CALL:
            sb_put(&s, "if (w65_irq_ready(z)) continue; ");
            emit_goto(&s, &done, in.target);
            break;
        case F_CJUMP:
            sb_printf(&s, "if (z->pc == 0x%XU) ", (unsigned)(in.target & 0xFFFF));
            emit_goto(&s, &done, in.target);
            sb_put(&s, " ");
            emit_goto(&s, &done, next_key(&in));
            break;
        default: sb_put(&s, "continue;"); break;
        }
        sb_put(&s, "\n");
    }
    sb_put(&s, "  }\n}\n");
    free(order);
    free(done.slots);
    if (s.failed) { free(s.buf); return 1; }
    out->source = s.buf;
    out->length = s.len;
    out->instructions = on;
    return 0;
}
