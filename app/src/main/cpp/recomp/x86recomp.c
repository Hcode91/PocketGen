// PocketGen 8086 static recompiler. See x86recomp.h.
#include "x86recomp.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "x86_ops.inc"

const char pg_x86_prelude[] =
    "void pg_fallback(x86* z);\n"
    "int pg_bank(x86* z);\n"
    "void pg_take_interrupts(x86* z);\n";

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

enum { F_SEQ, F_JUMP, F_CJUMP, F_FAR, F_CALL, F_FARCALL, F_DYN, F_FAULT };

typedef struct {
    uint16_t cs, ip;
    int len;
    int prefixes;
    int ovr;        // segment override or -1
    int rep;
    int op;
    const pg_x86_op *info;
    int mod, reg, rm;
    int disp;
    int32_t imm;
    uint16_t imm2;
    uint16_t next;
} insn;

static uint32_t lin(uint16_t cs, uint16_t ip) { return (((uint32_t)cs << 4) + ip) & 0xFFFFF; }

static int byte_at(const pg_x86_config *cfg, uint16_t cs, uint16_t ip) {
    return cfg->fetch(cfg->user, lin(cs, ip));
}

// Returns 0 when the instruction can't be translated.
static int decode(const pg_x86_config *cfg, uint16_t cs, uint16_t ip, insn *in) {
    memset(in, 0, sizeof *in);
    in->cs = cs;
    in->ip = ip;
    in->ovr = -1;
    uint16_t p = ip;
    int b;
    for (int guard = 0;; guard++) {
        if (guard > 8) return 0;
        b = byte_at(cfg, cs, p++);
        if (b < 0) return 0;
        if (b == 0x26 || b == 0x2E || b == 0x36 || b == 0x3E) { in->ovr = (b >> 3) & 3; in->prefixes++; continue; }
        if (b == 0xF2 || b == 0xF3) { in->rep = b; in->prefixes++; continue; }
        if (b == 0xF0 || b == 0xF1) { in->prefixes++; continue; }
        break;
    }
    in->op = b;
    const pg_x86_op *info = cfg->model ? &pg_x286_ops[b] : &pg_x86_ops[b];
    if (!info->valid) return 0;
    in->mod = 3;
    if (info->modrm) {
        int m = byte_at(cfg, cs, p++);
        if (m < 0) return 0;
        in->mod = m >> 6;
        in->reg = (m >> 3) & 7;
        in->rm = m & 7;
        if (in->mod == 1) {
            int d = byte_at(cfg, cs, p++);
            if (d < 0) return 0;
            in->disp = (int8_t)d;
        } else if (in->mod == 2 || (in->mod == 0 && in->rm == 6)) {
            int lo = byte_at(cfg, cs, p++), hi = byte_at(cfg, cs, p++);
            if (lo < 0 || hi < 0) return 0;
            in->disp = (int16_t)(lo | hi << 8);
        }
    }
    if (info->valid == 2) {
        int g = cfg->model ? pg_x286_group_index[b] : pg_x86_group_index[b];
        info = cfg->model ? &pg_x286_groups[g][in->reg] : &pg_x86_groups[g][in->reg];
        if (!info->valid) return 0;
    }
    in->info = info;
    int lo, hi;
    switch (info->imm) {
    case 1: case 3:
        lo = byte_at(cfg, cs, p++);
        if (lo < 0) return 0;
        in->imm = info->imm == 3 ? (int8_t)lo : lo;
        break;
    case 2: case 4:
        lo = byte_at(cfg, cs, p++); hi = byte_at(cfg, cs, p++);
        if (lo < 0 || hi < 0) return 0;
        in->imm = info->imm == 4 ? (int16_t)(lo | hi << 8) : (lo | hi << 8);
        break;
    case 6: {
        int b0 = byte_at(cfg, cs, p++), b1 = byte_at(cfg, cs, p++), b2 = byte_at(cfg, cs, p++);
        if (b0 < 0 || b1 < 0 || b2 < 0) return 0;
        in->imm = b0 | b1 << 8;
        in->imm2 = (uint16_t)b2;
        break;
    }
    case 5: {
        int b0 = byte_at(cfg, cs, p++), b1 = byte_at(cfg, cs, p++), b2 = byte_at(cfg, cs, p++), b3 = byte_at(cfg, cs, p++);
        if (b0 < 0 || b1 < 0 || b2 < 0 || b3 < 0) return 0;
        in->imm = b0 | b1 << 8;
        in->imm2 = (uint16_t)(b2 | b3 << 8);
        break;
    }
    }
    in->next = p;
    in->len = (uint16_t)(p - ip);
    return 1;
}

static uint16_t target(const insn *in) { return (uint16_t)(in->next + in->imm); }

// ---------------------------------------------------------------------------
// Emitting

static void ea_expr(const insn *in, char *out, size_t n) {
    static const char *base[8] = {"z->r[BX] + z->r[SI]", "z->r[BX] + z->r[DI]", "z->r[BP] + z->r[SI]", "z->r[BP] + z->r[DI]",
                                  "z->r[SI]", "z->r[DI]", "z->r[BP]", "z->r[BX]"};
    if (in->mod == 0 && in->rm == 6) snprintf(out, n, "(uint16_t)0x%X", (unsigned)(uint16_t)in->disp);
    else if (in->disp) snprintf(out, n, "(uint16_t)(%s + %d)", base[in->rm], in->disp);
    else snprintf(out, n, "(uint16_t)(%s)", base[in->rm]);
}

static int default_seg(const insn *in) {
    if (in->mod == 0 && in->rm == 6) return 3;
    return (in->rm == 2 || in->rm == 3 || in->rm == 6) ? 2 : 3;
}

static void emit_body(sb *s, const insn *in) {
    static const char *sregs[4] = {"ES", "CS", "SS", "DS"};
    char ea[96], seg[32], dseg[32], tmp[160];
    ea_expr(in, ea, sizeof ea);
    snprintf(seg, sizeof seg, "SEGB(z, %s)", sregs[in->ovr >= 0 ? in->ovr : default_seg(in)]);
    snprintf(dseg, sizeof dseg, "SEGB(z, %s)", sregs[in->ovr >= 0 ? in->ovr : 3]);
    int mem = in->mod != 3;
    const char *b = in->info->body;
    while (*b) {
        if (*b != '@') { char c[2] = {*b++, 0}; sb_put(s, c); continue; }
#define TOK(t) (!strncmp(b, t, sizeof(t) - 1) ? (b += sizeof(t) - 1, 1) : 0)
        if (TOK("@SETRM8(")) {
            if (mem) sb_printf(s, "wr8(z, %s, %s, ", seg, ea);
            else sb_printf(s, "(B8(z, %d)) = (", in->rm);
        } else if (TOK("@SETRM16(")) {
            if (mem) sb_printf(s, "wr16(z, %s, %s, ", seg, ea);
            else sb_printf(s, "(z->r[%d]) = (", in->rm);
        } else if (TOK("@RM8")) {
            if (mem) sb_printf(s, "rd8(z, %s, %s)", seg, ea);
            else sb_printf(s, "B8(z, %d)", in->rm);
        } else if (TOK("@RM16")) {
            if (mem) sb_printf(s, "rd16(z, %s, %s)", seg, ea);
            else sb_printf(s, "z->r[%d]", in->rm);
        } else if (TOK("@R8")) {
            sb_printf(s, "B8(z, %d)", in->reg);
        } else if (TOK("@R16")) {
            sb_printf(s, "z->r[%d]", in->reg);
        } else if (TOK("@SR")) {
            sb_printf(s, "z->sreg[%d]", in->reg & 3);
        } else if (TOK("@EA")) {
            sb_put(s, ea);
        } else if (TOK("@SEG")) {
            sb_put(s, seg);
        } else if (TOK("@DSEG")) {
            sb_put(s, dseg);
        } else if (TOK("@IMM8")) {
            sb_printf(s, "(uint8_t)0x%X", (unsigned)(uint8_t)in->imm);
        } else if (TOK("@IMM16")) {
            sb_printf(s, "(uint16_t)0x%X", (unsigned)(uint16_t)in->imm);
        } else if (TOK("@SIMM8")) {
            sb_printf(s, "(uint16_t)0x%X", (unsigned)(uint16_t)(int16_t)(int8_t)in->imm);
        } else if (TOK("@POFF")) {
            sb_printf(s, "(uint16_t)0x%X", (unsigned)(uint16_t)in->imm);
        } else if (TOK("@PSEG")) {
            sb_printf(s, "(uint16_t)0x%X", (unsigned)in->imm2);
        } else if (TOK("@NEXT")) {
            sb_printf(s, "(uint16_t)0x%X", (unsigned)in->next);
        } else if (TOK("@TGT")) {
            sb_printf(s, "(uint16_t)0x%X", (unsigned)target(in));
        } else if (TOK("@OPR")) {
            sb_printf(s, "%d", in->op & 7);
        } else if (TOK("@OP")) {
            sb_printf(s, "%d", in->op);
        } else if (TOK("@REG")) {
            sb_printf(s, "%d", in->reg);
        } else if (TOK("@THIS")) {
            sb_printf(s, "(uint16_t)0x%X", (unsigned)in->ip);
        } else if (TOK("@REP")) {
            sb_printf(s, "%d", in->rep);
        } else {
            snprintf(tmp, sizeof tmp, "/* bad token */");
            sb_put(s, tmp);
            s->failed = 1;
            return;
        }
#undef TOK
    }
}

static uint32_t key_of(uint16_t cs, uint16_t ip) { return (uint32_t)cs << 16 | ip; }

static void emit_goto(sb *s, const keyset *done, uint32_t key) {
    if (ks_has(done, key)) sb_printf(s, "goto L_%08X;", (unsigned)key);
    else sb_put(s, "continue;");
}

int pg_x86_recompile(const pg_x86_config *cfg, pg_recomp_result *out) {
    memset(out, 0, sizeof *out);
    keyset done;
    if (!ks_init(&done, 1 << 18)) return 1;
    // Worklist walk.
    int wcap = 1 << 16, wn = 0;
    uint32_t *work = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)wcap);
    uint32_t *order = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(1 << 17));
    int on = 0;
    if (!work || !order) { free(work); free(order); free(done.slots); return 1; }
    keyset queued;
    if (!ks_init(&queued, 1 << 18)) { free(work); free(order); free(done.slots); return 1; }
#define PUSH(k) do { uint32_t k_ = (k); if (ks_add(&queued, k_)) { if (wn == wcap) { wcap *= 2; uint32_t *nw = (uint32_t *)realloc(work, sizeof(uint32_t) * (size_t)wcap); if (!nw) break; work = nw; } work[wn++] = k_; } } while (0)
    for (int i = 0; i < cfg->entry_count; i++) PUSH(cfg->entries[i]);
    while (wn && on < (1 << 17)) {
        uint32_t k = work[--wn];
        uint16_t cs = (uint16_t)(k >> 16), ip = (uint16_t)k;
        insn in;
        if (!decode(cfg, cs, ip, &in)) continue;
        ks_add(&done, k);
        order[on++] = k;
        switch (in.info->flow) {
        case F_SEQ: case F_FAULT: PUSH(key_of(cs, in.next)); break;
        case F_JUMP: PUSH(key_of(cs, target(&in))); break;
        case F_CJUMP: PUSH(key_of(cs, target(&in))); PUSH(key_of(cs, in.next)); break;
        case F_CALL: PUSH(key_of(cs, target(&in))); PUSH(key_of(cs, in.next)); break;
        case F_FAR: PUSH(key_of(in.imm2, (uint16_t)in.imm)); break;
        case F_FARCALL: PUSH(key_of(in.imm2, (uint16_t)in.imm)); PUSH(key_of(cs, in.next)); break;
        case F_DYN:
            // returns from interrupts, indirect calls and HLT come back here
            if (in.op == 0xCC || in.op == 0xCD || in.op == 0xCE || in.op == 0xF4 || in.op == 0xFF) PUSH(key_of(cs, in.next));
            break;
        }
    }
#undef PUSH
    free(work);
    free(queued.slots);

    sb s = {0};
    sb_put(&s, "void pg_run(x86* const z, unsigned long until) {\n");
    sb_put(&s, "  if (z->cyc < until) pg_take_interrupts(z);\n");
    sb_put(&s, "  for (;;) {\n");
    sb_put(&s, "    if (z->cyc >= until) return;\n");
    sb_put(&s, "    if (z->halted) { pg_fallback(z); continue; }\n");
    sb_put(&s, "    switch ((uint32_t)z->sreg[CS] << 16 | z->ip) {\n");
    for (int i = 0; i < on; i++) sb_printf(&s, "    case 0x%08XU: goto L_%08X;\n", (unsigned)order[i], (unsigned)order[i]);
    sb_put(&s, "    default: pg_fallback(z); continue;\n    }\n");
    for (int i = 0; i < on; i++) {
        uint32_t k = order[i];
        insn in;
        decode(cfg, (uint16_t)(k >> 16), (uint16_t)k, &in);
        sb_printf(&s, "  L_%08X:\n", (unsigned)k);
        if (cfg->guard) {
            // the instruction's bytes, as one window of the dirty map
            uint32_t a = lin(in.cs, in.ip);
            unsigned len = (unsigned)in.len;
            sb_printf(&s, "    if (z->cyc >= until) { z->ip = 0x%X; return; }\n", (unsigned)in.ip);
            sb_printf(&s, "    if ((*(const uint32_t *)(z->dirtymap + 0x%X) >> %u) & 0x%XU) { z->ip = 0x%X; pg_fallback(z); continue; }\n",
                      (unsigned)(a >> 3), (unsigned)(a & 7), (unsigned)((1u << len) - 1), (unsigned)in.ip);
        } else if (cfg->check_every_instruction) sb_printf(&s, "    if (z->cyc >= until) { z->ip = 0x%X; return; }\n", (unsigned)in.ip);
        int cyc = (in.mod == 3 ? in.info->cyc : in.info->mcyc) + 2 * in.prefixes;
        sb_printf(&s, "    z->ip = 0x%X; z->cyc += %d;\n    ", (unsigned)in.next, cyc);
        emit_body(&s, &in);
        sb_put(&s, "\n    ");
        uint16_t cs = in.cs;
        switch (in.info->flow) {
        case F_SEQ: emit_goto(&s, &done, key_of(cs, in.next)); break;
        case F_FAULT:
            sb_put(&s, "if (z->redirected) { z->redirected = 0; continue; } ");
            emit_goto(&s, &done, key_of(cs, in.next));
            break;
        case F_JUMP: case F_CALL: emit_goto(&s, &done, key_of(cs, target(&in))); break;
        case F_CJUMP:
            sb_printf(&s, "if (z->ip == 0x%X) { ", (unsigned)target(&in));
            emit_goto(&s, &done, key_of(cs, target(&in)));
            sb_put(&s, " } ");
            emit_goto(&s, &done, key_of(cs, in.next));
            break;
        case F_FAR: case F_FARCALL: emit_goto(&s, &done, key_of(in.imm2, (uint16_t)in.imm)); break;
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
