// Sony SPC700 interpreter. See spc700.h.
#include "spc700.h"

static const uint8_t cycles[256] = {
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 4, 6, 8,  // 0x
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 6, 5, 2, 2, 4, 6,  // 1x
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 4, 5, 4,  // 2x
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 6, 5, 2, 2, 3, 8,  // 3x
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 4, 6, 6,  // 4x
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 4, 5, 2, 2, 4, 3,  // 5x
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 4, 5, 5,  // 6x
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 3, 6,  // 7x
    2, 8, 4, 5, 3, 4, 3, 6, 2, 6, 5, 4, 5, 2, 4, 5,  // 8x
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 12, 5, // 9x
    3, 8, 4, 5, 3, 4, 3, 6, 2, 6, 4, 4, 5, 2, 4, 4,  // Ax
    2, 8, 4, 5, 4, 5, 5, 6, 5, 5, 5, 5, 2, 2, 3, 4,  // Bx
    3, 8, 4, 5, 4, 5, 4, 7, 2, 5, 6, 4, 5, 2, 4, 9,  // Cx
    2, 8, 4, 5, 5, 6, 6, 7, 4, 5, 5, 5, 2, 2, 6, 3,  // Dx
    2, 8, 4, 5, 3, 4, 3, 6, 2, 4, 5, 3, 4, 3, 4, 3,  // Ex
    2, 8, 4, 5, 4, 5, 5, 6, 3, 4, 5, 4, 2, 2, 4, 3,  // Fx
};

#define RD(a) s->read(s->userdata, (uint16_t)(a))
#define WR(a, v) s->write(s->userdata, (uint16_t)(a), (uint8_t)(v))

static inline uint8_t fetch(spc700 *s) { uint8_t v = RD(s->pc); s->pc++; return v; }
static inline uint16_t fetch16(spc700 *s) { uint16_t lo = fetch(s); return (uint16_t)(lo | fetch(s) << 8); }
static inline uint16_t dp(spc700 *s, unsigned o) { return (uint16_t)((s->psw & SP_P ? 0x100 : 0) | (o & 0xFF)); }
static inline uint16_t rd16dp(spc700 *s, uint8_t o) { uint16_t lo = RD(dp(s, o)); return (uint16_t)(lo | RD(dp(s, o + 1u)) << 8); }
static inline void push(spc700 *s, uint8_t v) { WR(0x100 | s->sp, v); s->sp--; }
static inline uint8_t pop(spc700 *s) { s->sp++; return RD(0x100 | s->sp); }
static inline void nz(spc700 *s, uint8_t v) { s->psw = (uint8_t)((s->psw & ~(SP_N | SP_Z)) | (v & 0x80) | (v ? 0 : SP_Z)); }
static inline void nz16(spc700 *s, uint16_t v) {
    s->psw = (uint8_t)((s->psw & ~(SP_N | SP_Z)) | ((v >> 8) & 0x80) | (v ? 0 : SP_Z));
}
static inline void setc(spc700 *s, int c) { s->psw = (uint8_t)((s->psw & ~SP_C) | (c ? SP_C : 0)); }

static uint8_t adc(spc700 *s, uint8_t a, uint8_t b) {
    int c = s->psw & SP_C;
    int r = a + b + c;
    uint8_t p = (uint8_t)(s->psw & ~(SP_N | SP_V | SP_H | SP_Z | SP_C));
    if (~(a ^ b) & (a ^ r) & 0x80) p |= SP_V;
    if (((a & 15) + (b & 15) + c) > 15) p |= SP_H;
    if (r > 0xFF) p |= SP_C;
    s->psw = p;
    nz(s, (uint8_t)r);
    return (uint8_t)r;
}
static uint8_t sbc(spc700 *s, uint8_t a, uint8_t b) { return adc(s, a, (uint8_t)~b); }
static void cmp(spc700 *s, uint8_t a, uint8_t b) {
    int r = a - b;
    setc(s, r >= 0);
    nz(s, (uint8_t)r);
}
// The six ALU operations: OR AND EOR CMP ADC SBC. Returns the result (CMP: a).
static uint8_t alu(spc700 *s, int op, uint8_t a, uint8_t b) {
    switch (op) {
    case 0: a |= b; nz(s, a); return a;
    case 1: a &= b; nz(s, a); return a;
    case 2: a ^= b; nz(s, a); return a;
    case 3: cmp(s, a, b); return a;
    case 4: return adc(s, a, b);
    default: return sbc(s, a, b);
    }
}
// Shifts: ASL ROL LSR ROR, then DEC INC
static uint8_t shift(spc700 *s, int op, uint8_t v) {
    int c;
    switch (op) {
    case 0: c = v >> 7; v = (uint8_t)(v << 1); setc(s, c); break;
    case 1: c = v >> 7; v = (uint8_t)(v << 1 | (s->psw & SP_C)); setc(s, c); break;
    case 2: c = v & 1; v = (uint8_t)(v >> 1); setc(s, c); break;
    case 3: c = v & 1; v = (uint8_t)(v >> 1 | (s->psw & SP_C) << 7); setc(s, c); break;
    case 4: v--; break;
    default: v++; break;
    }
    nz(s, v);
    return v;
}

static int branch(spc700 *s, int cond) {
    int8_t r = (int8_t)fetch(s);
    if (!cond) return 0;
    s->pc = (uint16_t)(s->pc + r);
    return 2;
}

int spc700_exec(spc700 *s) {
    uint8_t op = fetch(s);
    int cyc = cycles[op];
    int hi = op >> 4, lo = op & 15;

    // ALU block: columns 4-9 of rows 0-B
    if (hi < 0xC && lo >= 4 && lo <= 9) {
        int k = hi >> 1, odd = hi & 1;
        uint8_t v;
        uint16_t a;
        switch (lo) {
        case 4:
            a = odd ? dp(s, fetch(s) + s->x) : dp(s, fetch(s));
            s->a = alu(s, k, s->a, RD(a));
            return cyc;
        case 5: { uint16_t w = fetch16(s); a = (uint16_t)(odd ? w + s->x : w); s->a = alu(s, k, s->a, RD(a)); return cyc; }
        case 6:
            if (odd) { uint16_t w = fetch16(s); a = (uint16_t)(w + s->y); }
            else a = dp(s, s->x);
            s->a = alu(s, k, s->a, RD(a));
            return cyc;
        case 7: {
            uint8_t d = fetch(s);
            uint16_t ptr = odd ? (uint16_t)(rd16dp(s, d) + s->y) : rd16dp(s, (uint8_t)(d + s->x));
            s->a = alu(s, k, s->a, RD(ptr));
            return cyc;
        }
        case 8:
            if (!odd) { s->a = alu(s, k, s->a, fetch(s)); return cyc; }
            { uint8_t imm = fetch(s); a = dp(s, fetch(s)); v = RD(a); v = alu(s, k, v, imm); if (k != 3) WR(a, v); }
            return cyc;
        default:  // 9
            if (!odd) {
                uint8_t src = RD(dp(s, fetch(s)));
                a = dp(s, fetch(s));
                v = alu(s, k, RD(a), src);
                if (k != 3) WR(a, v);
            } else {
                uint8_t src = RD(dp(s, s->y));
                a = dp(s, s->x);
                v = alu(s, k, RD(a), src);
                if (k != 3) WR(a, v);
            }
            return cyc;
        }
    }
    // column 1: TCALL; 2: SET1/CLR1; 3: BBS/BBC
    if (lo == 1) {
        push(s, (uint8_t)(s->pc >> 8));
        push(s, (uint8_t)s->pc);
        uint16_t v = (uint16_t)(0xFFDE - hi * 2);
        uint16_t t = RD(v);
        s->pc = (uint16_t)(t | RD(v + 1) << 8);
        return cyc;
    }
    if (lo == 2) {
        uint16_t a = dp(s, fetch(s));
        uint8_t m = (uint8_t)(1 << (hi >> 1));
        uint8_t v = RD(a);
        WR(a, (hi & 1) ? (v & ~m) : (v | m));
        return cyc;
    }
    if (lo == 3) {
        uint8_t v = RD(dp(s, fetch(s)));
        int bit = (v >> (hi >> 1)) & 1;
        return cyc + branch(s, (hi & 1) ? !bit : bit);
    }
    // even rows column 0: flag ops; odd rows: branches
    if (lo == 0) {
        static const uint8_t mask[8] = {SP_N, SP_V, SP_C, SP_Z};
        if (hi & 1) {
            int k = hi >> 1;
            int flag = (s->psw & mask[k >> 1]) != 0;
            return cyc + branch(s, (k & 1) ? flag : !flag);
        }
        switch (hi) {
        case 0x0: return cyc;                                          // NOP
        case 0x2: s->psw &= (uint8_t)~SP_P; return cyc;                // CLRP
        case 0x4: s->psw |= SP_P; return cyc;                          // SETP
        case 0x6: s->psw &= (uint8_t)~SP_C; return cyc;                // CLRC
        case 0x8: s->psw |= SP_C; return cyc;                          // SETC
        case 0xA: s->psw |= SP_I; return cyc;                          // EI
        case 0xC: s->psw &= (uint8_t)~SP_I; return cyc;                // DI
        default: s->psw &= (uint8_t)~(SP_V | SP_H); return cyc;        // CLRV
        }
    }

    switch (op) {
    // --- shifts and increments on memory and registers
    case 0x0B: case 0x2B: case 0x4B: case 0x6B: case 0x8B: case 0xAB: {
        uint16_t a = dp(s, fetch(s));
        WR(a, shift(s, hi >> 1, RD(a)));
        return cyc;
    }
    case 0x1B: case 0x3B: case 0x5B: case 0x7B: case 0x9B: case 0xBB: {
        uint16_t a = dp(s, fetch(s) + s->x);
        WR(a, shift(s, hi >> 1, RD(a)));
        return cyc;
    }
    case 0x0C: case 0x2C: case 0x4C: case 0x6C: case 0x8C: case 0xAC: {
        uint16_t a = fetch16(s);
        WR(a, shift(s, hi >> 1, RD(a)));
        return cyc;
    }
    case 0x1C: case 0x3C: case 0x5C: case 0x7C: case 0x9C: case 0xBC:
        s->a = shift(s, hi >> 1, s->a);
        return cyc;
    case 0x1D: s->x = shift(s, 4, s->x); return cyc;
    case 0x3D: s->x = shift(s, 5, s->x); return cyc;
    case 0xDC: s->y = shift(s, 4, s->y); return cyc;
    case 0xFC: s->y = shift(s, 5, s->y); return cyc;

    // --- bit operations on m.b
    case 0x0A: case 0x2A: case 0x4A: case 0x6A: case 0x8A: case 0xAA: case 0xCA: case 0xEA: {
        uint16_t w = fetch16(s);
        uint16_t a = w & 0x1FFF;
        int b = w >> 13;
        uint8_t v = RD(a);
        int bit = (v >> b) & 1, c = s->psw & SP_C;
        switch (op) {
        case 0x0A: setc(s, c | bit); break;
        case 0x2A: setc(s, c | !bit); break;
        case 0x4A: setc(s, c & bit); break;
        case 0x6A: setc(s, c & !bit); break;
        case 0x8A: setc(s, c ^ bit); break;
        case 0xAA: setc(s, bit); break;
        case 0xCA: WR(a, (uint8_t)((v & ~(1 << b)) | (c << b))); break;
        default: WR(a, (uint8_t)(v ^ (1 << b))); break;
        }
        return cyc;
    }

    // --- 16-bit
    case 0x1A: case 0x3A: {  // DECW, INCW
        uint8_t d = fetch(s);
        uint16_t w = rd16dp(s, d);
        w = (uint16_t)(w + (op == 0x3A ? 1 : -1));
        WR(dp(s, d), (uint8_t)w);
        WR(dp(s, d + 1u), (uint8_t)(w >> 8));
        nz16(s, w);
        return cyc;
    }
    case 0x5A: {  // CMPW YA,d
        uint16_t w = rd16dp(s, fetch(s));
        uint16_t ya = (uint16_t)(s->y << 8 | s->a);
        int r = ya - w;
        setc(s, r >= 0);
        nz16(s, (uint16_t)r);
        return cyc;
    }
    case 0x7A: case 0x9A: {  // ADDW, SUBW
        uint16_t w = rd16dp(s, fetch(s));
        uint16_t ya = (uint16_t)(s->y << 8 | s->a);
        int r;
        uint8_t p = (uint8_t)(s->psw & ~(SP_N | SP_V | SP_H | SP_Z | SP_C));
        if (op == 0x7A) {
            r = ya + w;
            if (((ya & 0xFFF) + (w & 0xFFF)) > 0xFFF) p |= SP_H;
            if (r > 0xFFFF) p |= SP_C;
            if (~(ya ^ w) & (ya ^ r) & 0x8000) p |= SP_V;
        } else {
            r = ya - w;
            if ((ya & 0xFFF) >= (w & 0xFFF)) p |= SP_H;
            if (r >= 0) p |= SP_C;
            if ((ya ^ w) & (ya ^ r) & 0x8000) p |= SP_V;
        }
        s->psw = p;
        nz16(s, (uint16_t)r);
        s->a = (uint8_t)r;
        s->y = (uint8_t)(r >> 8);
        return cyc;
    }
    case 0xBA: {  // MOVW YA,d
        uint16_t w = rd16dp(s, fetch(s));
        s->a = (uint8_t)w;
        s->y = (uint8_t)(w >> 8);
        nz16(s, w);
        return cyc;
    }
    case 0xDA: {  // MOVW d,YA
        uint8_t d = fetch(s);
        WR(dp(s, d), s->a);
        WR(dp(s, d + 1u), s->y);
        return cyc;
    }

    // --- moves
    case 0xC4: WR(dp(s, fetch(s)), s->a); return cyc;
    case 0xD4: WR(dp(s, fetch(s) + s->x), s->a); return cyc;
    case 0xC5: WR(fetch16(s), s->a); return cyc;
    case 0xD5: { uint16_t w = fetch16(s); WR((uint16_t)(w + s->x), s->a); return cyc; }
    case 0xD6: { uint16_t w = fetch16(s); WR((uint16_t)(w + s->y), s->a); return cyc; }
    case 0xC6: WR(dp(s, s->x), s->a); return cyc;
    case 0xC7: { uint8_t d = fetch(s); WR(rd16dp(s, (uint8_t)(d + s->x)), s->a); return cyc; }
    case 0xD7: { uint8_t d = fetch(s); WR((uint16_t)(rd16dp(s, d) + s->y), s->a); return cyc; }
    case 0xE4: s->a = RD(dp(s, fetch(s))); nz(s, s->a); return cyc;
    case 0xF4: s->a = RD(dp(s, fetch(s) + s->x)); nz(s, s->a); return cyc;
    case 0xE5: s->a = RD(fetch16(s)); nz(s, s->a); return cyc;
    case 0xF5: { uint16_t w = fetch16(s); s->a = RD((uint16_t)(w + s->x)); nz(s, s->a); return cyc; }
    case 0xF6: { uint16_t w = fetch16(s); s->a = RD((uint16_t)(w + s->y)); nz(s, s->a); return cyc; }
    case 0xE6: s->a = RD(dp(s, s->x)); nz(s, s->a); return cyc;
    case 0xE7: { uint8_t d = fetch(s); s->a = RD(rd16dp(s, (uint8_t)(d + s->x))); nz(s, s->a); return cyc; }
    case 0xF7: { uint8_t d = fetch(s); s->a = RD((uint16_t)(rd16dp(s, d) + s->y)); nz(s, s->a); return cyc; }
    case 0xE8: s->a = fetch(s); nz(s, s->a); return cyc;
    case 0xCD: s->x = fetch(s); nz(s, s->x); return cyc;
    case 0x8D: s->y = fetch(s); nz(s, s->y); return cyc;
    case 0xD8: WR(dp(s, fetch(s)), s->x); return cyc;
    case 0xD9: WR(dp(s, fetch(s) + s->y), s->x); return cyc;
    case 0xC9: WR(fetch16(s), s->x); return cyc;
    case 0xF8: s->x = RD(dp(s, fetch(s))); nz(s, s->x); return cyc;
    case 0xF9: s->x = RD(dp(s, fetch(s) + s->y)); nz(s, s->x); return cyc;
    case 0xE9: s->x = RD(fetch16(s)); nz(s, s->x); return cyc;
    case 0xCB: WR(dp(s, fetch(s)), s->y); return cyc;
    case 0xDB: WR(dp(s, fetch(s) + s->x), s->y); return cyc;
    case 0xCC: WR(fetch16(s), s->y); return cyc;
    case 0xEB: s->y = RD(dp(s, fetch(s))); nz(s, s->y); return cyc;
    case 0xFB: s->y = RD(dp(s, fetch(s) + s->x)); nz(s, s->y); return cyc;
    case 0xEC: s->y = RD(fetch16(s)); nz(s, s->y); return cyc;
    case 0x5D: s->x = s->a; nz(s, s->x); return cyc;
    case 0x7D: s->a = s->x; nz(s, s->a); return cyc;
    case 0xDD: s->a = s->y; nz(s, s->a); return cyc;
    case 0xFD: s->y = s->a; nz(s, s->y); return cyc;
    case 0x9D: s->x = s->sp; nz(s, s->x); return cyc;
    case 0xBD: s->sp = s->x; return cyc;
    case 0xAF: WR(dp(s, s->x), s->a); s->x++; return cyc;
    case 0xBF: s->a = RD(dp(s, s->x)); s->x++; nz(s, s->a); return cyc;
    case 0xFA: { uint8_t v = RD(dp(s, fetch(s))); WR(dp(s, fetch(s)), v); return cyc; }
    case 0x8F: { uint8_t v = fetch(s); WR(dp(s, fetch(s)), v); return cyc; }

    // --- compares on X and Y
    case 0xC8: cmp(s, s->x, fetch(s)); return cyc;
    case 0x3E: cmp(s, s->x, RD(dp(s, fetch(s)))); return cyc;
    case 0x1E: cmp(s, s->x, RD(fetch16(s))); return cyc;
    case 0xAD: cmp(s, s->y, fetch(s)); return cyc;
    case 0x7E: cmp(s, s->y, RD(dp(s, fetch(s)))); return cyc;
    case 0x5E: cmp(s, s->y, RD(fetch16(s))); return cyc;

    // --- stack
    case 0x0D: push(s, s->psw); return cyc;
    case 0x2D: push(s, s->a); return cyc;
    case 0x4D: push(s, s->x); return cyc;
    case 0x6D: push(s, s->y); return cyc;
    case 0x8E: s->psw = pop(s); return cyc;
    case 0xAE: s->a = pop(s); return cyc;
    case 0xCE: s->x = pop(s); return cyc;
    case 0xEE: s->y = pop(s); return cyc;

    // --- flow
    case 0x2F: return cyc + branch(s, 1) - 2;  // BRA (always 4)
    case 0x2E: {  // CBNE d,r
        uint8_t v = RD(dp(s, fetch(s)));
        return cyc + branch(s, s->a != v);
    }
    case 0xDE: {  // CBNE d+X,r
        uint8_t v = RD(dp(s, fetch(s) + s->x));
        return cyc + branch(s, s->a != v);
    }
    case 0x6E: {  // DBNZ d,r
        uint16_t a = dp(s, fetch(s));
        uint8_t v = (uint8_t)(RD(a) - 1);
        WR(a, v);
        return cyc + branch(s, v != 0);
    }
    case 0xFE: s->y--; return cyc + branch(s, s->y != 0);
    case 0x5F: s->pc = fetch16(s); return cyc;
    case 0x1F: {
        uint16_t w = (uint16_t)(fetch16(s) + s->x);
        uint16_t t = RD(w);
        s->pc = (uint16_t)(t | RD((uint16_t)(w + 1)) << 8);
        return cyc;
    }
    case 0x3F: {
        uint16_t t = fetch16(s);
        push(s, (uint8_t)(s->pc >> 8));
        push(s, (uint8_t)s->pc);
        s->pc = t;
        return cyc;
    }
    case 0x4F: {
        uint8_t u = fetch(s);
        push(s, (uint8_t)(s->pc >> 8));
        push(s, (uint8_t)s->pc);
        s->pc = (uint16_t)(0xFF00 | u);
        return cyc;
    }
    case 0x6F: { uint16_t t = pop(s); s->pc = (uint16_t)(t | pop(s) << 8); return cyc; }
    case 0x7F: { s->psw = pop(s); uint16_t t = pop(s); s->pc = (uint16_t)(t | pop(s) << 8); return cyc; }
    case 0x0F: {
        push(s, (uint8_t)(s->pc >> 8));
        push(s, (uint8_t)s->pc);
        push(s, s->psw);
        s->psw = (uint8_t)((s->psw | SP_B) & ~SP_I);
        uint16_t t = RD(0xFFDE);
        s->pc = (uint16_t)(t | RD(0xFFDF) << 8);
        return cyc;
    }

    // --- read-modify-write on absolute bits
    case 0x0E: case 0x4E: {  // TSET1, TCLR1
        uint16_t a = fetch16(s);
        uint8_t v = RD(a);
        nz(s, (uint8_t)(s->a - v));
        WR(a, op == 0x0E ? (v | s->a) : (v & ~s->a));
        return cyc;
    }

    // --- arithmetic oddities
    case 0xCF: {  // MUL YA
        uint16_t r = (uint16_t)(s->y * s->a);
        s->a = (uint8_t)r;
        s->y = (uint8_t)(r >> 8);
        nz(s, s->y);
        return cyc;
    }
    case 0x9E: {  // DIV YA,X
        unsigned ya = (unsigned)(s->y << 8 | s->a), x = s->x;
        uint8_t p = (uint8_t)(s->psw & ~(SP_V | SP_H));
        if (s->y >= x) p |= SP_V;
        if ((s->y & 15) >= (x & 15)) p |= SP_H;
        s->psw = p;
        if (s->y < (x << 1)) {
            s->a = (uint8_t)(ya / x);
            s->y = (uint8_t)(ya % x);
        } else {
            s->a = (uint8_t)(255 - (ya - (x << 9)) / (256 - x));
            s->y = (uint8_t)(x + (ya - (x << 9)) % (256 - x));
        }
        nz(s, s->a);
        return cyc;
    }
    case 0x9F: s->a = (uint8_t)(s->a >> 4 | s->a << 4); nz(s, s->a); return cyc;  // XCN
    case 0xDF:  // DAA
        if ((s->psw & SP_C) || s->a > 0x99) { s->a = (uint8_t)(s->a + 0x60); s->psw |= SP_C; }
        if ((s->psw & SP_H) || (s->a & 15) > 9) s->a = (uint8_t)(s->a + 6);
        nz(s, s->a);
        return cyc;
    case 0xBE:  // DAS
        if (!(s->psw & SP_C) || s->a > 0x99) { s->a = (uint8_t)(s->a - 0x60); s->psw &= (uint8_t)~SP_C; }
        if (!(s->psw & SP_H) || (s->a & 15) > 9) s->a = (uint8_t)(s->a - 6);
        nz(s, s->a);
        return cyc;
    case 0xED: s->psw ^= SP_C; return cyc;  // NOTC
    case 0xEF: case 0xFF: s->pc--; s->halted = 1; return cyc;  // SLEEP, STOP
    }
    return cyc;
}
