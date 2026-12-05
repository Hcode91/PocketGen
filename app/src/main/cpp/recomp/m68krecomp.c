// PocketGen 68000 static recompiler. See m68krecomp.h.
#include "m68krecomp.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "m68k_ops.inc"

const char pg_m68k_prelude[] =
    "void pg_fallback(m68k* z);\n"
    "int pg_bank(m68k* z);\n"
    "void pg_take_interrupts(m68k* z);\n";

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

enum { F_SEQ, F_JUMP, F_CJUMP, F_CALL, F_DYN, F_FAULT };
enum { T_NONE, T_REL, T_DBCC, T_EA };

static uint16_t opmap[65536];

static void build_opmap(void) {
    static int ready;
    if (ready) return;
    for (unsigned i = 0; i < sizeof pg_m68k_runs / sizeof pg_m68k_runs[0]; i++)
        for (unsigned k = 0; k < pg_m68k_runs[i][1]; k++) opmap[pg_m68k_runs[i][0] + k] = (uint16_t)pg_m68k_runs[i][2];
    ready = 1;
}

typedef struct {
    uint32_t pc, next;
    uint16_t op;
    uint16_t x[10];
    const pg_m68k_handler *h;
    int has_target;
    uint32_t target;
} insn;

static int decode(const pg_m68k_config *cfg, uint32_t pc, insn *in) {
    memset(in, 0, sizeof *in);
    if (pc & 1) return 0;
    int w = cfg->fetch16(cfg->user, pc);
    if (w < 0) return 0;
    in->pc = pc;
    in->op = (uint16_t)w;
    int hi = opmap[in->op];
    if (!hi) return 0;
    in->h = &pg_m68k_handlers[hi - 1];
    for (int i = 0; i < in->h->ext; i++) {
        int e = cfg->fetch16(cfg->user, (pc + 2 + 2 * (uint32_t)i) & 0xFFFFFF);
        if (e < 0) return 0;
        in->x[i] = (uint16_t)e;
    }
    in->next = (pc + 2 + 2 * (uint32_t)in->h->ext) & 0xFFFFFF;
    switch (in->h->target) {
    case T_REL:
        in->has_target = 1;
        if (in->h->ext) in->target = pc + 2 + (uint32_t)(int32_t)(int16_t)in->x[0];
        else in->target = pc + 2 + (uint32_t)(int32_t)(int8_t)(in->op & 0xFF);
        break;
    case T_DBCC:
        in->has_target = 1;
        in->target = pc + 2 + (uint32_t)(int32_t)(int16_t)in->x[0];
        break;
    case T_EA: {
        int mode = in->op & 0x3F;
        in->has_target = 1;
        if (mode == 0x38) in->target = (uint32_t)(int32_t)(int16_t)in->x[0];
        else if (mode == 0x39) in->target = (uint32_t)in->x[0] << 16 | in->x[1];
        else if (mode == 0x3A) in->target = pc + 2 + (uint32_t)(int32_t)(int16_t)in->x[0];
        else in->has_target = 0;
        break;
    }
    }
    in->target &= 0xFFFFFF;
    return 1;
}

// ---------------------------------------------------------------------------
// Emitting

static void emit_body(sb *s, const insn *in) {
    const char *b = in->h->body;
    while (*b) {
        if (*b != '@') { char c[2] = {*b++, 0}; sb_put(s, c); continue; }
#define TOK(t) (!strncmp(b, t, sizeof(t) - 1) ? (b += sizeof(t) - 1, 1) : 0)
        if (TOK("@RY")) sb_printf(s, "%d", in->op & 7);
        else if (TOK("@RX")) sb_printf(s, "%d", (in->op >> 9) & 7);
        else if (TOK("@PC")) sb_printf(s, "0x%XU", (unsigned)in->pc);
        else if (TOK("@NEXT")) sb_printf(s, "0x%XU", (unsigned)in->next);
        else if (TOK("@OP")) sb_printf(s, "0x%XU", (unsigned)in->op);
        else if (b[1] == 'X' && b[2] >= '0' && b[2] <= '9') {
            sb_printf(s, "0x%XU", (unsigned)in->x[b[2] - '0']);
            b += 3;
        } else { s->failed = 1; return; }
#undef TOK
    }
}

static void emit_goto(sb *s, const keyset *done, uint32_t key) {
    if (ks_has(done, key)) sb_printf(s, "{ if (z->cyc < until) goto L_%06X; return; }", (unsigned)key);
    else sb_put(s, "continue;");
}

int pg_m68k_recompile(const pg_m68k_config *cfg, pg_recomp_result *out) {
    memset(out, 0, sizeof *out);
    build_opmap();
    keyset done, queued;
    if (!ks_init(&done, 1 << 19)) return 1;
    if (!ks_init(&queued, 1 << 19)) { free(done.slots); return 1; }
    int wcap = 1 << 16, wn = 0, ocap = 1 << 18, on = 0;
    uint32_t *work = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)wcap);
    uint32_t *order = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)ocap);
    if (!work || !order) { free(work); free(order); free(done.slots); free(queued.slots); return 1; }
#define PUSH(k) do { uint32_t k_ = (k) & 0xFFFFFF; if (ks_add(&queued, k_)) { if (wn == wcap) { wcap *= 2; uint32_t *nw = (uint32_t *)realloc(work, sizeof(uint32_t) * (size_t)wcap); if (!nw) break; work = nw; } work[wn++] = k_; } } while (0)
    for (int i = 0; i < cfg->entry_count; i++) PUSH(cfg->entries[i]);
    while (wn && on < ocap) {
        uint32_t k = work[--wn];
        insn in;
        if (!decode(cfg, k, &in)) continue;
        ks_add(&done, k);
        order[on++] = k;
        switch (in.h->flow) {
        case F_SEQ: case F_FAULT: PUSH(in.next); break;
        case F_JUMP: if (in.has_target) PUSH(in.target); break;
        case F_CJUMP: PUSH(in.target); PUSH(in.next); break;
        case F_CALL: if (in.has_target) PUSH(in.target); PUSH(in.next); break;
        case F_DYN: PUSH(in.next); break;  // JSR (An), STOP etc. come back here
        }
    }
#undef PUSH
    free(work);
    free(queued.slots);

    sb s = {0};
    sb_put(&s, "void pg_run(m68k* const z, unsigned long until) {\n");
    sb_put(&s, "  for (;;) {\n");
    sb_put(&s, "    if (z->cyc >= until) return;\n");
    sb_put(&s, "    if (z->irq_level > ((z->sr >> 8) & 7) || z->irq_level == 7) pg_take_interrupts(z);\n");
    sb_put(&s, "    if (z->stopped) { pg_fallback(z); continue; }\n");
    sb_put(&s, "    switch (z->pc) {\n");
    for (int i = 0; i < on; i++) sb_printf(&s, "    case 0x%06XU: goto L_%06X;\n", (unsigned)order[i], (unsigned)order[i]);
    sb_put(&s, "    default: pg_fallback(z); continue;\n    }\n");
    for (int i = 0; i < on; i++) {
        insn in;
        decode(cfg, order[i], &in);
        sb_printf(&s, "  L_%06X:\n", (unsigned)in.pc);
        if (cfg->check_every_instruction) sb_printf(&s, "    if (z->cyc >= until) { z->pc = 0x%XU; return; }\n", (unsigned)in.pc);
        if (cfg->guard) {
            unsigned len = (unsigned)((in.next - in.pc) & 0xFFFFFF);
            sb_printf(&s, "    if ((*(const uint32_t *)(z->dirtymap + 0x%X) >> %u) & 0x%XU) { z->pc = 0x%XU; pg_fallback(z); continue; }\n",
                      (unsigned)(in.pc >> 3), (unsigned)(in.pc & 7), (unsigned)((1u << len) - 1), (unsigned)in.pc);
        }
        sb_printf(&s, "    z->pc = 0x%XU; z->cyc += %d;\n    { ", (unsigned)in.next, in.h->cyc);
        emit_body(&s, &in);
        sb_put(&s, " }\n    ");
        // anything that rewrites SR can unmask an interrupt: back to the dispatcher
        if (strstr(in.h->body, "set_sr(")) { sb_put(&s, "continue;\n"); continue; }
        if (in.h->flow == F_FAULT) sb_put(&s, "if (z->redirected) { z->redirected = 0; continue; } ");
        // a store can acknowledge one interrupt and expose another
        if (strstr(in.h->body, "wr8(") || strstr(in.h->body, "wr16(") || strstr(in.h->body, "wr32(") || strstr(in.h->body, "movem_to_mem("))
            sb_put(&s, "if (z->irq_level > ((z->sr >> 8) & 7)) continue; ");
        switch (in.h->flow) {
        case F_SEQ: case F_FAULT: emit_goto(&s, &done, in.next); break;
        case F_JUMP: case F_CALL:
            if (in.has_target) emit_goto(&s, &done, in.target);
            else sb_put(&s, "continue;");
            break;
        case F_CJUMP:
            sb_printf(&s, "if (z->pc == 0x%XU) { ", (unsigned)in.target);
            emit_goto(&s, &done, in.target);
            sb_put(&s, " } ");
            emit_goto(&s, &done, in.next);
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
