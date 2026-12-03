// PocketGen Z80 static recompiler. See z80recomp.h.
#include "z80recomp.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Cycle tables and helpers come from the shared runtime; the recompiler only
// needs the tables, so silence unused-function warnings for the rest.
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../z80/z80rt.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include "z80_snippets.inc"

const char pg_z80_prelude[] =
    "#define IZH (*iz >> 8)\n"
    "#define IZL (*iz & 0xFF)\n"
    "static inline void pg_cond_jump(z80* const z, uint16_t addr, bool c) {\n"
    "  if (c) jump(z, addr);\n"
    "  z->mem_ptr = addr;\n"
    "}\n"
    "static inline void pg_cond_call(z80* const z, uint16_t addr, bool c) {\n"
    "  if (c) { call(z, addr); z->cyc += 7; }\n"
    "  z->mem_ptr = addr;\n"
    "}\n"
    "static inline void pg_cond_jr(z80* const z, int8_t d, bool c) {\n"
    "  if (c) { jr(z, d); z->cyc += 5; }\n"
    "}\n"
    "void pg_fallback(z80* z);\n"
    "int pg_bank(z80* z);\n"
    "void pg_take_interrupts(z80* z);\n";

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
    char tmp[512];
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
// Decoding

enum flow {
    F_SEQ,       // falls through
    F_JUMP,      // unconditional jump to target
    F_CJUMP,     // jump to target or fall through
    F_CALL,      // call target (return address is a successor)
    F_CCALL,     // call target or fall through
    F_RET,       // computed, no fallthrough (ret, jp (hl), reti/retn)
    F_CRET,      // computed or fall through
    F_SELF,      // block repeat (ldir...): loops to itself or falls through
    F_HALT,      // stops; resumes at fallthrough after an interrupt
    F_DISPATCH,  // falls through, but must go back through the dispatcher
};

typedef struct {
    int len;          // total bytes, 0 when undecodable
    enum flow flow;
    int has_target;
    uint16_t target;
    int is_ei;
} insn;

typedef struct {
    const pg_recomp_config *cfg;
} ctx;

static int in_window(const pg_recomp_config *cfg, uint16_t a) {
    return cfg->window && a >= cfg->window->lo && a <= cfg->window->hi;
}

// Byte at addr for code living in bank_id; -1 if not ROM or if addr sits in a
// different region than the instruction's own (we never translate an
// instruction that straddles a region boundary).
static int code_byte(const pg_recomp_config *cfg, int bank_id, uint16_t start, uint16_t addr) {
    if (in_window(cfg, start) != in_window(cfg, addr)) return -1;
    int bank = bank_id > 0 ? bank_id - 1 : 0;
    return cfg->fetch(cfg->user, bank, addr);
}

static int is_out_main(uint8_t op) { return op == 0xD3; }
static int is_out_ed(uint8_t op) {
    return op == 0x41 || op == 0x49 || op == 0x51 || op == 0x59 || op == 0x61 ||
           op == 0x69 || op == 0x71 || op == 0x79 || op == 0xA3 || op == 0xAB ||
           op == 0xB3 || op == 0xBB;
}

// Decode the unprefixed opcode at `at` (its operands start at at+1).
static void decode_main(const pg_recomp_config *cfg, int bank_id, uint16_t start,
                        uint16_t at, insn *in, int depth);

static void decode_ed(const pg_recomp_config *cfg, int bank_id, uint16_t start,
                      uint16_t at, insn *in) {
    int op = code_byte(cfg, bank_id, start, (uint16_t)(at + 1));
    if (op < 0) { in->len = 0; return; }
    int n = pg_snip_ed[op] ? pg_snip_ed_operands[op] : 0;
    for (int i = 0; i < n; i++)
        if (code_byte(cfg, bank_id, start, (uint16_t)(at + 2 + i)) < 0) { in->len = 0; return; }
    in->len = (uint16_t)(at - start) + 2 + n;
    switch (op) {
    case 0x45: case 0x55: case 0x5D: case 0x65: case 0x6D: case 0x75: case 0x7D:
    case 0x4D:
        in->flow = F_RET; break;
    case 0xB0: case 0xB8: case 0xB1: case 0xB9: case 0xB2: case 0xBA:
        // pc -= 2 lands on the ED byte (which is the start unless prefixed)
        in->flow = F_SELF; in->has_target = 1; in->target = at; break;
    case 0xB3: case 0xBB:
        // otir/otdr loop and also write a port
        in->flow = cfg->dispatch_after_out ? F_DISPATCH : F_SELF;
        in->has_target = 1; in->target = at; break;
    default:
        in->flow = (cfg->dispatch_after_out && is_out_ed((uint8_t)op)) ? F_DISPATCH : F_SEQ;
    }
}

static void decode_ddfd(const pg_recomp_config *cfg, int bank_id, uint16_t start,
                        uint16_t at, insn *in, int depth) {
    int op = code_byte(cfg, bank_id, start, (uint16_t)(at + 1));
    if (op < 0) { in->len = 0; return; }
    if (op == 0xCB) {
        for (int i = 2; i < 4; i++)
            if (code_byte(cfg, bank_id, start, (uint16_t)(at + i)) < 0) { in->len = 0; return; }
        in->len = (uint16_t)(at - start) + 4;
        in->flow = F_SEQ;
        return;
    }
    if (pg_snip_ddfd[op]) {
        int n = pg_snip_ddfd_operands[op];
        for (int i = 0; i < n; i++)
            if (code_byte(cfg, bank_id, start, (uint16_t)(at + 2 + i)) < 0) { in->len = 0; return; }
        in->len = (uint16_t)(at - start) + 2 + n;
        in->flow = (op == 0xE9) ? F_RET : F_SEQ;
        return;
    }
    // Any other opcode runs as if unprefixed.
    decode_main(cfg, bank_id, start, (uint16_t)(at + 1), in, depth + 1);
}

static void decode_main(const pg_recomp_config *cfg, int bank_id, uint16_t start,
                        uint16_t at, insn *in, int depth) {
    if (depth > 8) { in->len = 0; return; }
    int op = code_byte(cfg, bank_id, start, at);
    if (op < 0) { in->len = 0; return; }
    if (op == 0xED) { decode_ed(cfg, bank_id, start, at, in); return; }
    if (op == 0xDD || op == 0xFD) { decode_ddfd(cfg, bank_id, start, at, in, depth); return; }
    if (op == 0xCB) {
        if (code_byte(cfg, bank_id, start, (uint16_t)(at + 1)) < 0) { in->len = 0; return; }
        in->len = (uint16_t)(at - start) + 2;
        in->flow = F_SEQ;
        return;
    }
    int n = pg_snip_main_operands[op];
    int b[2] = {0, 0};
    for (int i = 0; i < n; i++) {
        b[i] = code_byte(cfg, bank_id, start, (uint16_t)(at + 1 + i));
        if (b[i] < 0) { in->len = 0; return; }
    }
    in->len = (uint16_t)(at - start) + 1 + n;
    uint16_t next = (uint16_t)(start + in->len);
    uint16_t w = (uint16_t)(b[0] | (b[1] << 8));
    in->flow = F_SEQ;
    switch (op) {
    case 0xC3: in->flow = F_JUMP; in->has_target = 1; in->target = w; break;
    case 0xC2: case 0xCA: case 0xD2: case 0xDA: case 0xE2: case 0xEA: case 0xF2: case 0xFA:
        in->flow = F_CJUMP; in->has_target = 1; in->target = w; break;
    case 0x18: in->flow = F_JUMP; in->has_target = 1; in->target = (uint16_t)(next + (int8_t)b[0]); break;
    case 0x10: case 0x20: case 0x28: case 0x30: case 0x38:
        in->flow = F_CJUMP; in->has_target = 1; in->target = (uint16_t)(next + (int8_t)b[0]); break;
    case 0xCD: in->flow = F_CALL; in->has_target = 1; in->target = w; break;
    case 0xC4: case 0xCC: case 0xD4: case 0xDC: case 0xE4: case 0xEC: case 0xF4: case 0xFC:
        in->flow = F_CCALL; in->has_target = 1; in->target = w; break;
    case 0xC9: case 0xE9: in->flow = F_RET; break;
    case 0xC0: case 0xC8: case 0xD0: case 0xD8: case 0xE0: case 0xE8: case 0xF0: case 0xF8:
        in->flow = F_CRET; break;
    case 0xC7: case 0xCF: case 0xD7: case 0xDF: case 0xE7: case 0xEF: case 0xF7: case 0xFF:
        in->flow = F_CALL; in->has_target = 1; in->target = (uint16_t)(op & 0x38); break;
    case 0x76: in->flow = F_HALT; break;
    case 0xFB: in->is_ei = 1; break;
    default:
        if (cfg->dispatch_after_out && is_out_main((uint8_t)op)) in->flow = F_DISPATCH;
    }
}

static void decode(const pg_recomp_config *cfg, uint32_t key, insn *in) {
    memset(in, 0, sizeof *in);
    decode_main(cfg, (int)(key >> 16), (uint16_t)key, (uint16_t)key, in, 0);
}

// ---------------------------------------------------------------------------
// Discovery

typedef struct {
    uint8_t *seen;      // indexed by key, (banks + 1) * 64K entries
    uint32_t *list;
    int count, cap;
    uint32_t *work;
    int wcount, wcap;
    int bank_ids;
} discovery;

static void push_work(discovery *d, uint32_t key) {
    if (d->seen[key]) return;
    d->seen[key] = 1;
    if (d->wcount == d->wcap) {
        d->wcap = d->wcap ? d->wcap * 2 : 1024;
        d->work = (uint32_t *)realloc(d->work, sizeof(uint32_t) * (size_t)d->wcap);
    }
    d->work[d->wcount++] = key;
}

// Queue a jump/call target reached from code in `from_bank_id`.
static void push_target(discovery *d, const pg_recomp_config *cfg, int from_bank_id, uint16_t t) {
    if (!in_window(cfg, t)) { push_work(d, PG_KEY(0, t)); return; }
    if (from_bank_id > 0) { push_work(d, PG_KEY(from_bank_id, t)); return; }
    for (int b = 0; b < cfg->window->banks; b++) push_work(d, PG_KEY(b + 1, t));
}

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

// ---------------------------------------------------------------------------
// Emission

static void emit_operand_snippet(sb *s, const pg_recomp_config *cfg, int bank_id,
                                 uint16_t start, const char *tpl, uint16_t base) {
    for (const char *p = tpl; *p; p++) {
        if (*p == '{' && (p[1] == 'B' || p[1] == 'W' || p[1] == 'D')) {
            char kind = p[1];
            int off = 0;
            const char *q = p + 2;
            while (*q >= '0' && *q <= '9') off = off * 10 + (*q++ - '0');
            if (*q != '}') { sb_put(s, "#error bad template\n"); return; }
            int lo = code_byte(cfg, bank_id, start, (uint16_t)(base + off));
            if (kind == 'W') {
                int hi = code_byte(cfg, bank_id, start, (uint16_t)(base + off + 1));
                sb_printf(s, "0x%04X", (unsigned)(lo | (hi << 8)));
            } else if (kind == 'B') {
                sb_printf(s, "0x%02X", (unsigned)lo);
            } else {
                sb_printf(s, "((int8_t)0x%02X)", (unsigned)lo);
            }
            p = q;
        } else {
            char c[2] = {*p, 0};
            sb_put(s, c);
        }
    }
}

static const char *const reg8[8] = {"z->b", "z->c", "z->d", "z->e", "z->h", "z->l", "hl", "z->a"};
static const char *const rotfn[8] = {"cb_rlc", "cb_rrc", "cb_rl", "cb_rr", "cb_sla", "cb_sra", "cb_sll", "cb_srl"};

static void emit_cb(sb *s, uint8_t op) {
    int x = (op >> 6) & 3, y = (op >> 3) & 7, zz = op & 7;
    sb_put(s, "z->cyc += 8; inc_r(z);\n");
    const char *R = reg8[zz];
    sb_put(s, "{ ");
    if (zz == 6) sb_put(s, "uint8_t hl = rb(z, get_hl(z)); ");
    switch (x) {
    case 0: sb_printf(s, "%s = %s(z, %s); ", R, rotfn[y], R); break;
    case 1:
        sb_printf(s, "cb_bit(z, %s, %d); ", R, y);
        if (zz == 6)
            sb_put(s, "z->yf = GET_BIT(5, z->mem_ptr >> 8); z->xf = GET_BIT(3, z->mem_ptr >> 8); z->cyc += 4; ");
        break;
    case 2: sb_printf(s, "%s &= ~(1 << %d); ", R, y); break;
    case 3: sb_printf(s, "%s |= 1 << %d; ", R, y); break;
    }
    if ((x == 0 || x == 2 || x == 3) && zz == 6) sb_put(s, "z->cyc += 7; ");
    if (zz == 6) sb_put(s, "wb(z, get_hl(z), hl); ");
    sb_put(s, "}\n");
}

static void emit_ddcb(sb *s, const char *iz, int8_t disp, uint8_t op) {
    int x = (op >> 6) & 3, y = (op >> 3) & 7, zz = op & 7;
    sb_printf(s, "{ uint16_t addr = displace(z, %s, (int8_t)%d); uint8_t val = rb(z, addr); uint8_t result = 0; ",
              iz, (int)disp);
    switch (x) {
    case 0: sb_printf(s, "result = %s(z, val); ", rotfn[y]); break;
    case 1:
        sb_printf(s, "result = cb_bit(z, val, %d); z->yf = GET_BIT(5, addr >> 8); z->xf = GET_BIT(3, addr >> 8); ", y);
        break;
    case 2: sb_printf(s, "result = val & ~(1 << %d); ", y); break;
    case 3: sb_printf(s, "result = val | (1 << %d); ", y); break;
    }
    if (x != 1 && zz != 6) sb_printf(s, "%s = result; ", reg8[zz]);
    if (x == 1) sb_put(s, "z->cyc += 20; ");
    else sb_put(s, "wb(z, addr, result); z->cyc += 23; ");
    sb_put(s, "(void)result; }\n");
}

// Emits the body of the opcode at `at`. `start` is the instruction start and
// `end` the address after its last byte (the value pc holds while the
// interpreter runs the opcode's statements).
static void emit_main(sb *s, const pg_recomp_config *cfg, int bank_id, uint16_t start,
                      uint16_t at, uint16_t end, int depth);

static void emit_ed(sb *s, const pg_recomp_config *cfg, int bank_id, uint16_t start, uint16_t at) {
    uint8_t op = (uint8_t)code_byte(cfg, bank_id, start, (uint16_t)(at + 1));
    sb_printf(s, "z->cyc += %d; inc_r(z);\n", cyc_00[0xED]);
    sb_printf(s, "z->cyc += %d; inc_r(z);\n", cyc_ed[op]);
    if (pg_snip_ed[op]) {
        sb_put(s, "{ ");
        emit_operand_snippet(s, cfg, bank_id, start, pg_snip_ed[op], (uint16_t)(at + 2));
        sb_put(s, " }\n");
    }
}

static void emit_ddfd(sb *s, const pg_recomp_config *cfg, int bank_id, uint16_t start,
                      uint16_t at, uint16_t end, int depth) {
    uint8_t prefix = (uint8_t)code_byte(cfg, bank_id, start, at);
    uint8_t op = (uint8_t)code_byte(cfg, bank_id, start, (uint16_t)(at + 1));
    const char *izp = prefix == 0xDD ? "&z->ix" : "&z->iy";
    const char *izv = prefix == 0xDD ? "z->ix" : "z->iy";
    sb_printf(s, "z->cyc += %d; inc_r(z);\n", cyc_00[prefix]);
    sb_printf(s, "z->cyc += %d; inc_r(z);\n", cyc_ddfd[op]);
    if (op == 0xCB) {
        int8_t d = (int8_t)code_byte(cfg, bank_id, start, (uint16_t)(at + 2));
        uint8_t cbop = (uint8_t)code_byte(cfg, bank_id, start, (uint16_t)(at + 3));
        emit_ddcb(s, izv, d, cbop);
        return;
    }
    if (pg_snip_ddfd[op]) {
        sb_printf(s, "{ uint16_t* const iz = %s; ", izp);
        emit_operand_snippet(s, cfg, bank_id, start, pg_snip_ddfd[op], (uint16_t)(at + 2));
        sb_put(s, " (void)iz; }\n");
        return;
    }
    // Behaves as the unprefixed opcode; R is not incremented twice.
    emit_main(s, cfg, bank_id, start, (uint16_t)(at + 1), end, depth + 1);
    sb_put(s, "z->r = (z->r & 0x80) | ((z->r - 1) & 0x7f);\n");
}

static void emit_main(sb *s, const pg_recomp_config *cfg, int bank_id, uint16_t start,
                      uint16_t at, uint16_t end, int depth) {
    uint8_t op = (uint8_t)code_byte(cfg, bank_id, start, at);
    (void)end;
    if (op == 0xED) { emit_ed(s, cfg, bank_id, start, at); return; }
    if (op == 0xDD || op == 0xFD) { emit_ddfd(s, cfg, bank_id, start, at, end, depth); return; }
    sb_printf(s, "z->cyc += %d; inc_r(z);\n", cyc_00[op]);
    if (op == 0xCB) {
        emit_cb(s, (uint8_t)code_byte(cfg, bank_id, start, (uint16_t)(at + 1)));
        return;
    }
    if (pg_snip_main[op]) {
        sb_put(s, "{ ");
        emit_operand_snippet(s, cfg, bank_id, start, pg_snip_main[op], (uint16_t)(at + 1));
        sb_put(s, " }\n");
    }
}

// Could the instruction at `at` store to memory at or above cfg->bank_write_lo?
// Stack writes (push/call/rst) are left out: stacks live in RAM below the
// mapper registers.
static int may_write_high(const pg_recomp_config *cfg, int bank_id, uint16_t at) {
    uint16_t lo = cfg->bank_write_lo;
    int b0 = code_byte(cfg, bank_id, at, at);
    int b1 = code_byte(cfg, bank_id, at, (uint16_t)(at + 1));
    int b2 = code_byte(cfg, bank_id, at, (uint16_t)(at + 2));
    int b3 = code_byte(cfg, bank_id, at, (uint16_t)(at + 3));
    if (b0 < 0) return 1;
    switch (b0) {
    case 0x22: case 0x32:  // ld (nn),hl / ld (nn),a
        return b1 < 0 || b2 < 0 || (uint16_t)(b1 | b2 << 8) + (b0 == 0x22) >= lo;
    case 0x02: case 0x12: case 0x34: case 0x35: case 0x36:
    case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x77:
        return 1;
    case 0xCB:
        return b1 < 0 || ((b1 & 7) == 6 && (b1 < 0x40 || b1 >= 0x80));
    case 0xED:
        if (b1 < 0) return 1;
        if ((b1 & 0xCF) == 0x43) return b2 < 0 || b3 < 0 || (uint16_t)(b2 | b3 << 8) + 1 >= lo;
        return b1 == 0x67 || b1 == 0x6F || (b1 >= 0xA0 && (b1 & 7) <= 2 && (b1 & 7) != 1 && b1 <= 0xBA);
    case 0xDD: case 0xFD:
        if (b1 < 0) return 1;
        if (b1 == 0x22) return b2 < 0 || b3 < 0 || (uint16_t)(b2 | b3 << 8) + 1 >= lo;
        if (b1 == 0x34 || b1 == 0x35 || b1 == 0x36) return 1;
        if (b1 >= 0x70 && b1 <= 0x77 && b1 != 0x76) return 1;
        if (b1 == 0xCB) {
            int op = code_byte(cfg, bank_id, at, (uint16_t)(at + 3));
            return op < 0 || op < 0x40 || op >= 0x80;
        }
        return 0;
    }
    return 0;
}

typedef struct {
    const uint32_t *keys;
    int count;
} keyset;

static int has_key(const keyset *ks, uint32_t k) {
    int lo = 0, hi = ks->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (ks->keys[mid] == k) return 1;
        if (ks->keys[mid] < k) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

// Transfer to target t from code in bank_id, if it is translated and its bank
// is known here; otherwise go back through the dispatcher.
static void emit_goto(sb *s, const pg_recomp_config *cfg, const keyset *ks, int bank_id, uint16_t t) {
    uint32_t k;
    if (!in_window(cfg, t)) k = PG_KEY(0, t);
    else if (bank_id > 0) k = PG_KEY(bank_id, t);
    else { sb_put(s, "continue;"); return; }
    if (!has_key(ks, k)) { sb_put(s, "continue;"); return; }
    sb_printf(s, "{ if (z->cyc < until) goto L_%X_%04X; return; }", (unsigned)(k >> 16), (unsigned)(k & 0xFFFF));
}

int pg_z80_recompile(const pg_recomp_config *cfg, pg_recomp_result *out) {
    memset(out, 0, sizeof *out);
    int bank_ids = 1 + (cfg->window ? cfg->window->banks : 0);

    discovery d;
    memset(&d, 0, sizeof d);
    d.bank_ids = bank_ids;
    d.seen = (uint8_t *)calloc((size_t)bank_ids << 16, 1);
    if (!d.seen) return -1;

    for (int i = 0; i < cfg->entry_count; i++) {
        uint32_t k = cfg->entries[i];
        int bid = (int)(k >> 16);
        if (bid >= bank_ids) continue;
        if (bid == 0) push_target(&d, cfg, 0, (uint16_t)k);
        else push_work(&d, k);
    }

    while (d.wcount > 0) {
        uint32_t key = d.work[--d.wcount];
        insn in;
        decode(cfg, key, &in);
        if (in.len == 0) continue;
        if (d.count == d.cap) {
            d.cap = d.cap ? d.cap * 2 : 4096;
            d.list = (uint32_t *)realloc(d.list, sizeof(uint32_t) * (size_t)d.cap);
        }
        d.list[d.count++] = key;
        int bid = (int)(key >> 16);
        uint16_t a = (uint16_t)key;
        uint16_t next = (uint16_t)(a + in.len);
        int falls = in.flow != F_JUMP && in.flow != F_RET;
        if (falls) {
            if (in_window(cfg, next) == in_window(cfg, a)) push_work(&d, PG_KEY(bid, next));
            else push_target(&d, cfg, 0, next);
        }
        if (in.has_target) push_target(&d, cfg, bid, in.target);
    }
    free(d.work);
    free(d.seen);
    qsort(d.list, (size_t)d.count, sizeof(uint32_t), cmp_u32);
    keyset ks = {d.list, d.count};

    sb s;
    memset(&s, 0, sizeof s);
    sb_put(&s, "// Generated by the PocketGen Z80 recompiler. Built from the user's own ROM.\n");
    sb_put(&s, "void pg_run(z80* const z, unsigned long until) {\n");
    if (cfg->irq_every_instruction) {
        // Every instruction (translated or interpreted) has already checked
        // for interrupts after itself; only a newly raised one needs taking,
        // before the first instruction of this slice.
        sb_put(&s, "  if (z->cyc < until && (z->nmi_pending || (z->int_pending && z->iff1))) pg_take_interrupts(z);\n");
    }
    sb_put(&s, "  for (;;) {\n");
    sb_put(&s, "    if (z->cyc >= until) return;\n");
    if (!cfg->irq_every_instruction)
        sb_put(&s, "    if (z->nmi_pending || (z->int_pending && z->iff1)) pg_take_interrupts(z);\n");
    sb_put(&s, "    if (z->halted) { pg_fallback(z); continue; }\n");
    sb_put(&s, "    uint32_t key = z->pc;\n");
    if (cfg->window)
        sb_printf(&s, "    if (key >= 0x%04X && key <= 0x%04X) key |= (uint32_t)(pg_bank(z) + 1) << 16;\n",
                  cfg->window->lo, cfg->window->hi);
    sb_put(&s, "    switch (key) {\n");
    for (int i = 0; i < d.count; i++)
        sb_printf(&s, "    case 0x%X: goto L_%X_%04X;\n", (unsigned)d.list[i],
                  (unsigned)(d.list[i] >> 16), (unsigned)(d.list[i] & 0xFFFF));
    sb_put(&s, "    default: pg_fallback(z); continue;\n    }\n");

    for (int i = 0; i < d.count; i++) {
        uint32_t key = d.list[i];
        int bid = (int)(key >> 16);
        uint16_t a = (uint16_t)key;
        insn in;
        decode(cfg, key, &in);
        uint16_t end = (uint16_t)(a + in.len);

        sb_printf(&s, "  L_%X_%04X:\n", (unsigned)bid, (unsigned)a);
        if (cfg->check_every_instruction) sb_put(&s, "    if (z->cyc >= until) return;\n");
        // The interpreter runs an opcode's statements with pc already past
        // its operands; set it the same way, then run the translated body.
        sb_printf(&s, "    z->pc = 0x%04X;\n", end);
        emit_main(&s, cfg, bid, a, a, end, 0);
        if (cfg->irq_every_instruction)
            sb_put(&s, "    if (z->iff_delay || z->nmi_pending || (z->int_pending && z->iff1)) {"
                       " unsigned long c0 = z->cyc; pg_take_interrupts(z); if (z->cyc != c0) continue; }\n");
        else if (in.is_ei) sb_put(&s, "    z->iff_delay = 0; z->iff1 = 1; z->iff2 = 1;\n");
        if (bid > 0 && cfg->bank_write_lo && may_write_high(cfg, bid, a))
            sb_printf(&s, "    if (pg_bank(z) != %d) continue;\n", bid - 1);

        int next_listed = (i + 1 < d.count) && d.list[i + 1] == PG_KEY(bid, end);
        int end_same_region = in_window(cfg, end) == in_window(cfg, a);
        sb_put(&s, "    ");
        switch (in.flow) {
        case F_SEQ:
            if (!next_listed) {
                if (end_same_region) emit_goto(&s, cfg, &ks, bid, end);
                else sb_put(&s, "continue;");
            }
            break;
        case F_JUMP:
        case F_CALL:
            emit_goto(&s, cfg, &ks, bid, in.target);
            break;
        case F_CJUMP:
        case F_CCALL:
        case F_SELF:
            sb_printf(&s, "if (z->pc == 0x%04X) ", in.target);
            emit_goto(&s, cfg, &ks, bid, in.target);
            if (!next_listed) {
                sb_put(&s, " ");
                if (end_same_region) emit_goto(&s, cfg, &ks, bid, end);
                else sb_put(&s, "continue;");
            }
            break;
        case F_CRET:
            sb_printf(&s, "if (z->pc != 0x%04X) continue;", end);
            if (!next_listed) {
                sb_put(&s, " ");
                if (end_same_region) emit_goto(&s, cfg, &ks, bid, end);
                else sb_put(&s, "continue;");
            }
            break;
        case F_RET:
        case F_HALT:
        case F_DISPATCH:
            sb_put(&s, "continue;");
            break;
        }
        sb_put(&s, "\n");
    }
    sb_put(&s, "  }\n}\n");

    if (s.failed) { free(s.buf); free(d.list); return -1; }
    out->source = s.buf;
    out->length = s.len;
    out->instructions = d.count;
    free(d.list);
    return 0;
}
