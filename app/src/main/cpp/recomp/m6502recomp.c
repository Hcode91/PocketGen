// PocketGen 6502 static recompiler. See m6502recomp.h.
#include "m6502recomp.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../m6502/m6502rt.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include "m6502_snippets.inc"

const char pg_m6502_prelude[] =
    "void pg_fallback(m6502* z);\n"
    "int pg_bank(m6502* z);\n"
    "void pg_take_interrupts(m6502* z);\n";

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

enum flow { F_SEQ, F_JUMP, F_CJUMP, F_CALL, F_RET, F_STOP };

typedef struct {
    int len;
    enum flow flow;
    int has_target;
    uint16_t target;
    int extra_entry;       // BRK: the return address
    uint16_t extra;
} insn;

static int in_window(const pg_m6502_config *cfg, uint16_t a) {
    return cfg->window && a >= cfg->window->lo && a <= cfg->window->hi;
}

// Region id: 0 outside the window, 1 + slot index inside it.
static int region(const pg_m6502_config *cfg, uint16_t a) {
    if (!in_window(cfg, a)) return 0;
    return cfg->slot_size ? 1 + (int)((a - cfg->window->lo) / cfg->slot_size) : 1;
}

static int code_byte(const pg_m6502_config *cfg, int bank_id, uint16_t start, uint16_t addr) {
    if (region(cfg, start) != region(cfg, addr)) return -1;
    return cfg->fetch(cfg->user, bank_id > 0 ? bank_id - 1 : 0, addr);
}

static void decode(const pg_m6502_config *cfg, uint32_t key, insn *in) {
    memset(in, 0, sizeof *in);
    int bid = (int)(key >> 16);
    uint16_t a = (uint16_t)key;
    int op = code_byte(cfg, bid, a, a);
    if (op < 0 || (op & PG_VOLATILE)) return;
    int n = pg_m6502_operands[op];
    int b[2] = {0, 0};
    for (int i = 0; i < n; i++) {
        b[i] = code_byte(cfg, bid, a, (uint16_t)(a + 1 + i));
        if (b[i] < 0) return;
        if (b[i] & PG_VOLATILE) {
            // rewritten operands are fine except where they decide the control flow
            switch (op) {
            case 0x4C: case 0x20: case 0x10: case 0x30: case 0x50: case 0x70: case 0x90: case 0xB0: case 0xD0: case 0xF0: return;
            }
            b[i] &= 0xFF;
        }
    }
    in->len = 1 + n;
    uint16_t next = (uint16_t)(a + in->len);
    uint16_t w = (uint16_t)(b[0] | (b[1] << 8));
    in->flow = F_SEQ;
    switch (op) {
    case 0x4C: in->flow = F_JUMP; in->has_target = 1; in->target = w; break;
    case 0x20: in->flow = F_CALL; in->has_target = 1; in->target = w; break;
    case 0x6C: case 0x60: case 0x40: in->flow = F_RET; break;
    case 0x00: in->flow = F_RET; in->extra_entry = 1; in->extra = (uint16_t)(a + 2); break;
    case 0x10: case 0x30: case 0x50: case 0x70: case 0x90: case 0xB0: case 0xD0: case 0xF0:
        in->flow = F_CJUMP; in->has_target = 1; in->target = (uint16_t)(next + (int8_t)b[0]); break;
    case 0x02: case 0x12: case 0x22: case 0x32: case 0x42: case 0x52: case 0x62: case 0x72:
    case 0x92: case 0xB2: case 0xD2: case 0xF2:
        in->flow = F_STOP; break;
    }
}

// Could this instruction write at or above `threshold`? (stores and
// read-modify-writes; zero-page forms never can)
static int may_write_high(int op, int b0, int b1, uint32_t threshold) {
    if (!threshold) return 0;
    uint16_t w = (uint16_t)(b0 | (b1 << 8));
    switch (op) {
    // absolute
    case 0x8D: case 0x8E: case 0x8C: case 0x0E: case 0x2E: case 0x4E: case 0x6E: case 0xCE: case 0xEE:
    case 0x0F: case 0x2F: case 0x4F: case 0x6F: case 0xCF: case 0xEF: case 0x8F:
        return w >= threshold;
    // absolute indexed
    case 0x9D: case 0x99: case 0x1E: case 0x3E: case 0x5E: case 0x7E: case 0xDE: case 0xFE:
    case 0x1F: case 0x3F: case 0x5F: case 0x7F: case 0xDF: case 0xFF:
    case 0x1B: case 0x3B: case 0x5B: case 0x7B: case 0xDB: case 0xFB:
    case 0x9F: case 0x9B: case 0x9C: case 0x9E:
        return (uint32_t)w + 0xFF >= threshold;
    // indirect: unknown target
    case 0x81: case 0x91: case 0x03: case 0x13: case 0x23: case 0x33: case 0x43: case 0x53:
    case 0x63: case 0x73: case 0xC3: case 0xD3: case 0xE3: case 0xF3: case 0x83: case 0x93:
        return 1;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Discovery

typedef struct {
    uint8_t *seen;
    uint32_t *list;
    int count, cap;
    uint32_t *work;
    int wcount, wcap;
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

static void push_target(discovery *d, const pg_m6502_config *cfg, int from_bank_id, uint16_t from, uint16_t t) {
    if (!in_window(cfg, t)) { push_work(d, PG_KEY(0, t)); return; }
    if (from_bank_id > 0 && region(cfg, from) == region(cfg, t)) { push_work(d, PG_KEY(from_bank_id, t)); return; }
    if (cfg->no_bank_guess) return;
    for (int b = 0; b < cfg->window->banks; b++) push_work(d, PG_KEY(b + 1, t));
}

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

// ---------------------------------------------------------------------------
// Emission

static void emit_snippet(sb *s, const pg_m6502_config *cfg, int bank_id, uint16_t start, const char *tpl) {
    uint16_t base = (uint16_t)(start + 1);
    for (const char *p = tpl; *p; p++) {
        if (*p == '{' && (p[1] == 'B' || p[1] == 'W')) {
            char kind = p[1];
            int off = 0;
            const char *q = p + 2;
            while (*q >= '0' && *q <= '9') off = off * 10 + (*q++ - '0');
            int lo = code_byte(cfg, bank_id, start, (uint16_t)(base + off));
            if (kind == 'W') {
                int hi = code_byte(cfg, bank_id, start, (uint16_t)(base + off + 1));
                if ((lo | hi) & PG_VOLATILE)
                    sb_printf(s, "((uint16_t)(rb(z, 0x%04X) | rb(z, 0x%04X) << 8))", (unsigned)(uint16_t)(base + off),
                              (unsigned)(uint16_t)(base + off + 1));
                else
                    sb_printf(s, "0x%04X", (unsigned)(lo | (hi << 8)));
            } else if (lo & PG_VOLATILE) {
                sb_printf(s, "rb(z, 0x%04X)", (unsigned)(uint16_t)(base + off));
            } else {
                sb_printf(s, "0x%02X", (unsigned)lo);
            }
            p = q;
        } else {
            char c[2] = {*p, 0};
            sb_put(s, c);
        }
    }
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

static void emit_goto(sb *s, const pg_m6502_config *cfg, const keyset *ks, int bank_id, uint16_t from, uint16_t t) {
    uint32_t k;
    if (!in_window(cfg, t)) k = PG_KEY(0, t);
    else if (bank_id > 0 && region(cfg, from) == region(cfg, t)) k = PG_KEY(bank_id, t);
    else { sb_put(s, "continue;"); return; }
    if (!has_key(ks, k)) { sb_put(s, "continue;"); return; }
    sb_printf(s, "{ if (z->cyc < until) goto L_%X_%04X; return; }", (unsigned)(k >> 16), (unsigned)(k & 0xFFFF));
}

int pg_m6502_recompile(const pg_m6502_config *cfg, pg_recomp_result *out) {
    memset(out, 0, sizeof *out);
    int bank_ids = 1 + (cfg->window ? cfg->window->banks : 0);
    discovery d;
    memset(&d, 0, sizeof d);
    d.seen = (uint8_t *)calloc((size_t)bank_ids << 16, 1);
    if (!d.seen) return -1;

    for (int i = 0; i < cfg->entry_count; i++) {
        uint32_t k = cfg->entries[i];
        int bid = (int)(k >> 16);
        if (bid >= bank_ids) continue;
        if (bid == 0) push_target(&d, cfg, 0, 0, (uint16_t)k);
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
        if (in.flow != F_JUMP && in.flow != F_RET && in.flow != F_STOP) {
            if (region(cfg, next) == region(cfg, a)) push_work(&d, PG_KEY(bid, next));
            else push_target(&d, cfg, 0, 0, next);
        }
        if (in.has_target) push_target(&d, cfg, bid, a, in.target);
        if (in.extra_entry) push_target(&d, cfg, bid, a, in.extra);
    }
    free(d.work);
    free(d.seen);
    qsort(d.list, (size_t)d.count, sizeof(uint32_t), cmp_u32);
    keyset ks = {d.list, d.count};

    sb s;
    memset(&s, 0, sizeof s);
    sb_put(&s, "// Generated by the PocketGen 6502 recompiler. Built from the user's own ROM.\n");
    sb_put(&s, "void pg_run(m6502* const z, unsigned long until) {\n  for (;;) {\n");
    sb_put(&s, "    if (z->cyc >= until) return;\n");
    sb_put(&s, "    if (z->nmi_pending || (z->irq_line && !(z->p & FI))) { pg_take_interrupts(z); continue; }\n");
    sb_put(&s, "    if (z->jammed) { pg_fallback(z); continue; }\n");
    sb_put(&s, "    uint32_t key = z->pc;\n");
    if (cfg->window)
        sb_printf(&s, "    if (key >= 0x%04X && key <= 0x%04X) key |= (uint32_t)(pg_bank(z) + 1) << 16;\n",
                  cfg->window->lo, cfg->window->hi);
    sb_put(&s, "    switch (key) {\n");
    for (int i = 0; i < d.count; i++)
        sb_printf(&s, "    case 0x%X: goto L_%X_%04X;\n", (unsigned)d.list[i], (unsigned)(d.list[i] >> 16),
                  (unsigned)(d.list[i] & 0xFFFF));
    sb_put(&s, "    default: pg_fallback(z); continue;\n    }\n");

    for (int i = 0; i < d.count; i++) {
        uint32_t key = d.list[i];
        int bid = (int)(key >> 16);
        uint16_t a = (uint16_t)key;
        insn in;
        decode(cfg, key, &in);
        uint16_t end = (uint16_t)(a + in.len);
        int op = code_byte(cfg, bid, a, a) & 0xFF;
        sb_printf(&s, "  L_%X_%04X:\n", (unsigned)bid, (unsigned)a);
        if (cfg->check_every_instruction) sb_put(&s, "    if (z->cyc >= until) return;\n");
        if (cfg->irq_every_instruction) sb_printf(&s, "    if (z->nmi_pending || (z->irq_line && !(z->p & FI))) { z->pc = 0x%04X; continue; }\n", a);
        sb_printf(&s, "    z->pc = 0x%04X; z->cyc += %d; ", end, m6502_cycles[op]);
        emit_snippet(&s, cfg, bid, a, pg_m6502_snip[op]);
        if (bid > 0) {
            int n = pg_m6502_operands[op];
            int b0 = n > 0 ? code_byte(cfg, bid, a, (uint16_t)(a + 1)) : 0;
            int b1 = n > 1 ? code_byte(cfg, bid, a, (uint16_t)(a + 2)) : 0;
            if ((b0 | b1) & PG_VOLATILE) b0 = b1 = 0xFF;  // unknown target: assume it may
            // A store may have switched the bank this code lives in; if so the
            // next instruction comes from the new bank, via the dispatcher.
            if (may_write_high(op, b0, b1, cfg->bank_write_threshold)) {
                if (cfg->slot_size)  // ask about this instruction's slot
                    sb_printf(&s, " { uint16_t pc_ = z->pc; z->pc = 0x%04X; int b_ = pg_bank(z); z->pc = pc_; if (b_ != %d) continue; }", a, bid - 1);
                else
                    sb_printf(&s, " if (pg_bank(z) != %d) continue;", bid - 1);
            }
        }
        sb_put(&s, "\n    ");
        int same_region = region(cfg, end) == region(cfg, a);
        // with small slots, falling into the next one must go through the dispatcher
        int next_listed = (i + 1 < d.count) && d.list[i + 1] == PG_KEY(bid, end) && (!cfg->slot_size || same_region);
        switch (in.flow) {
        case F_SEQ:
            if (!next_listed) {
                if (same_region) emit_goto(&s, cfg, &ks, bid, a, end);
                else sb_put(&s, "continue;");
            }
            break;
        case F_JUMP:
        case F_CALL:
            emit_goto(&s, cfg, &ks, bid, a, in.target);
            break;
        case F_CJUMP:
            sb_printf(&s, "if (z->pc == 0x%04X) ", in.target);
            emit_goto(&s, cfg, &ks, bid, a, in.target);
            if (!next_listed) {
                sb_put(&s, " ");
                if (same_region) emit_goto(&s, cfg, &ks, bid, a, end);
                else sb_put(&s, "continue;");
            }
            break;
        case F_RET:
        case F_STOP:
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
