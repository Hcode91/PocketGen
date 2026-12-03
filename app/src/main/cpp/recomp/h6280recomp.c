// PocketGen HuC6280 static recompiler. See h6280recomp.h.
#include "h6280recomp.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "h6280_ops.inc"

const char pg_h6280_prelude[] =
    "void pg_fallback(h6280* z);\n"
    "int pg_bank(h6280* z);\n"
    "void pg_take_interrupts(h6280* z);\n";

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

enum { F_SEQ, F_JUMP, F_CJUMP, F_CALL, F_DYN, F_STORE };
enum { T_NONE, T_ABS, T_REL, T_REL2 };

typedef struct {
    int page;
    uint16_t pc, next;
    uint8_t o[7];
    const pg_h6280_op *h;
    int has_target;
    uint16_t target;
} insn;

static uint32_t key_of(int page, uint16_t addr) { return (uint32_t)page << 16 | addr; }

static int decode(const pg_h6280_config *cfg, uint32_t key, insn *in) {
    memset(in, 0, sizeof *in);
    in->page = (int)(key >> 16) & 0xFF;
    in->pc = (uint16_t)key;
    int slot = in->pc >> 13;
    for (int i = 0; i < 7; i++) {
        uint16_t a = (uint16_t)(in->pc + i);
        if (i > 0 && i >= in->h->len) break;
        if ((a >> 13) != slot) return 0;  // runs into the next slot
        int b = cfg->fetch(cfg->user, in->page, a & 0x1FFF);
        if (b < 0) return 0;
        in->o[i] = (uint8_t)b;
        if (i == 0) in->h = &pg_h6280_ops[b];
    }
    in->next = (uint16_t)(in->pc + in->h->len);
    switch (in->h->target) {
    case T_ABS: in->has_target = 1; in->target = (uint16_t)(in->o[1] | in->o[2] << 8); break;
    case T_REL: in->has_target = 1; in->target = (uint16_t)(in->next + (int8_t)in->o[1]); break;
    case T_REL2: in->has_target = 1; in->target = (uint16_t)(in->next + (int8_t)in->o[2]); break;
    }
    return 1;
}

static int same_slot(const insn *in, uint16_t a) { return (a >> 13) == (in->pc >> 13); }

// ---------------------------------------------------------------------------
// Emitting

static void emit_body(sb *s, const insn *in) {
    const char *b = in->h->body;
    while (*b) {
        if (*b != '@') { char c[2] = {*b++, 0}; sb_put(s, c); continue; }
#define TOK(t) (!strncmp(b, t, sizeof(t) - 1) ? (b += sizeof(t) - 1, 1) : 0)
#define W(i) ((unsigned)(in->o[i] | in->o[(i) + 1] << 8))
        if (TOK("@B1")) sb_printf(s, "0x%XU", in->o[1]);
        else if (TOK("@B2")) sb_printf(s, "0x%XU", in->o[2]);
        else if (TOK("@W1")) sb_printf(s, "(uint16_t)0x%XU", W(1));
        else if (TOK("@W2")) sb_printf(s, "(uint16_t)0x%XU", W(2));
        else if (TOK("@W3")) sb_printf(s, "(uint16_t)0x%XU", W(3));
        else if (TOK("@W5")) sb_printf(s, "(uint16_t)0x%XU", W(5));
        else if (TOK("@PC")) sb_printf(s, "(uint16_t)0x%XU", in->pc);
        else if (TOK("@NEXT")) sb_printf(s, "(uint16_t)0x%XU", in->next);
        else { s->failed = 1; return; }
#undef W
#undef TOK
    }
}

static void emit_goto(sb *s, const keyset *done, const insn *in, uint16_t t) {
    uint32_t key = key_of(in->page, t);
    if (same_slot(in, t) && ks_has(done, key))
        sb_printf(s, "{ if (z->cyc < until) goto L_%06X; return; }", (unsigned)key);
    else
        sb_put(s, "continue;");
}

int pg_h6280_recompile(const pg_h6280_config *cfg, pg_recomp_result *out) {
    memset(out, 0, sizeof *out);
    keyset done, queued;
    if (!ks_init(&done, 1 << 19)) return 1;
    if (!ks_init(&queued, 1 << 19)) { free(done.slots); return 1; }
    int wcap = 1 << 16, wn = 0, ocap = 1 << 18, on = 0;
    uint32_t *work = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)wcap);
    uint32_t *order = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)ocap);
    if (!work || !order) { free(work); free(order); free(done.slots); free(queued.slots); return 1; }
#define PUSH(k) do { uint32_t k_ = (k); if (ks_add(&queued, k_)) { if (wn == wcap) { wcap *= 2; uint32_t *nw = (uint32_t *)realloc(work, sizeof(uint32_t) * (size_t)wcap); if (!nw) break; work = nw; } work[wn++] = k_; } } while (0)
#define PUSH_LOCAL(in, a) do { if (same_slot(&(in), (a))) PUSH(key_of((in).page, (a))); } while (0)
    for (int i = 0; i < cfg->entry_count; i++) PUSH(cfg->entries[i]);
    while (wn && on < ocap) {
        uint32_t k = work[--wn];
        insn in;
        if (!decode(cfg, k, &in)) continue;
        ks_add(&done, k);
        order[on++] = k;
        switch (in.h->flow) {
        case F_SEQ: case F_STORE: PUSH_LOCAL(in, in.next); break;
        case F_JUMP: PUSH_LOCAL(in, in.target); break;
        case F_CJUMP: PUSH_LOCAL(in, in.target); PUSH_LOCAL(in, in.next); break;
        case F_CALL: PUSH_LOCAL(in, in.target); PUSH_LOCAL(in, in.next); break;
        case F_DYN: PUSH_LOCAL(in, in.next); break;  // CLI, TAM, indirect jumps: often fall through or return here
        }
    }
#undef PUSH_LOCAL
#undef PUSH
    free(work);
    free(queued.slots);

    sb s = {0};
    sb_put(&s, "void pg_run(h6280* const z, unsigned long until) {\n");
    sb_put(&s, "  for (;;) {\n");
    sb_put(&s, "    if (z->cyc >= until) return;\n");
    sb_put(&s, "    if (h6280_irq_ready(z)) pg_take_interrupts(z);\n");
    sb_put(&s, "    switch ((uint32_t)z->mpr[z->pc >> 13] << 16 | z->pc) {\n");
    for (int i = 0; i < on; i++) sb_printf(&s, "    case 0x%06XU: goto L_%06X;\n", (unsigned)order[i], (unsigned)order[i]);
    sb_put(&s, "    default: pg_fallback(z); continue;\n    }\n");
    for (int i = 0; i < on; i++) {
        insn in;
        decode(cfg, order[i], &in);
        sb_printf(&s, "  L_%06X:\n", (unsigned)order[i]);
        if (cfg->check_every_instruction) sb_printf(&s, "    if (z->cyc >= until) { z->pc = 0x%XU; return; }\n", (unsigned)in.pc);
        sb_printf(&s, "    z->pc = 0x%XU; HCYC(z, %d);\n    { ", (unsigned)in.next, in.h->cyc);
        emit_body(&s, &in);
        sb_put(&s, " }\n    ");
        switch (in.h->flow) {
        case F_SEQ: emit_goto(&s, &done, &in, in.next); break;
        case F_STORE:
            // a store can unmask an interrupt (IRQ mask register, VDC control)
            sb_put(&s, "if (h6280_irq_ready(z)) continue; ");
            emit_goto(&s, &done, &in, in.next);
            break;
        case F_JUMP: emit_goto(&s, &done, &in, in.target); break;
        case F_CALL:
            sb_put(&s, "if (h6280_irq_ready(z)) continue; ");
            emit_goto(&s, &done, &in, in.target);
            break;
        case F_CJUMP:
            sb_printf(&s, "if (z->pc == 0x%XU) ", (unsigned)in.target);
            emit_goto(&s, &done, &in, in.target);
            sb_put(&s, " ");
            emit_goto(&s, &done, &in, in.next);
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
