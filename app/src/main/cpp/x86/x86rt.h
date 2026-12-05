// 8086 runtime shared by the interpreter (x86.c) and recompiled code: the CPU
// state and the helpers each instruction's body calls. Embedded into recompiled
// code, so it must compile with TinyCC and needs no system headers.
// Written for PocketGen.
#ifndef PG_X86RT_H
#define PG_X86RT_H

#ifdef PG_TCC
typedef unsigned char uint8_t;
typedef signed char int8_t;
typedef unsigned short uint16_t;
typedef short int16_t;
typedef unsigned int uint32_t;
typedef int int32_t;
#else
#include <stdint.h>
#endif

enum { AX, CX, DX, BX, SP, BP, SI, DI };
enum { ES, CS, SS, DS };

#define F_CF 0x0001
#define F_PF 0x0004
#define F_AF 0x0010
#define F_ZF 0x0040
#define F_SF 0x0080
#define F_TF 0x0100
#define F_IF 0x0200
#define F_DF 0x0400
#define F_OF 0x0800
#define F_ARITH (F_CF | F_PF | F_AF | F_ZF | F_SF | F_OF)

typedef struct x86 {
    uint16_t r[8];
    uint16_t sreg[4];
    uint16_t ip, flags;
    uint8_t *mem;                    // 1 MB
    unsigned long cyc;
    void *userdata;
    uint8_t (*port_in)(struct x86 *z, uint16_t port);
    void (*port_out)(struct x86 *z, uint16_t port, uint8_t v);
    // Hardware interrupt line (from the board's PIC) and its acknowledge,
    // which returns the vector or -1.
    uint8_t intr;
    int (*irq_ack)(struct x86 *z);
    uint8_t halted;
    uint8_t inhibit;                 // no interrupt before the next instruction (STI, MOV/POP SS)
    // Set by an instruction that changes CS:IP in a way the recompiler can't
    // follow statically (interrupts raised by DIV/AAM/INTO).
    uint8_t redirected;
    // Instruction start, for HLE traps and faults.
    uint16_t op_cs, op_ip;
    // 0: 8088; 1: 80286 in real mode (186 instructions, flags bits 12-15
    // read as 0, shift counts masked to 5 bits, PUSH SP pushes the old SP).
    uint8_t model;
    // Video memory behind A0000-AFFFF when set (EGA / VGA planes).
    uint8_t vga_on;
    uint8_t (*vga_rd)(struct x86 *z, uint32_t a);
    void (*vga_wr)(struct x86 *z, uint32_t a, uint8_t v);
    // Bytes the recompiled code was made from (one bit per byte, NULL when
    // not watched). A write that changes one marks it in dirtymap, and the
    // recompiled code runs that instruction on the interpreter from then on.
    uint8_t *codemap, *dirtymap;
    unsigned long dirty_count;
} x86;

#define B8(z, n) (((uint8_t *)&(z)->r[(n) & 3])[(n) >> 2])
#define SEGB(z, s) ((uint32_t)(z)->sreg[s] << 4)

static inline uint8_t rdl(x86 *z, uint32_t a) {
    if (z->vga_on && (a >> 16) == 0xA) return z->vga_rd(z, a);
    return z->mem[a];
}
static inline void wrl(x86 *z, uint32_t a, uint8_t v) {
    if (z->vga_on && (a >> 16) == 0xA) { z->vga_wr(z, a, v); return; }
    if (z->codemap && (z->codemap[a >> 3] >> (a & 7) & 1) && z->mem[a] != v) {
        z->dirtymap[a >> 3] |= (uint8_t)(1 << (a & 7));
        z->dirty_count++;
    }
    z->mem[a] = v;
}
static inline uint8_t rd8(x86 *z, uint32_t segb, uint16_t off) {
    return rdl(z, (segb + off) & 0xFFFFF);
}
static inline uint16_t rd16(x86 *z, uint32_t segb, uint16_t off) {
    return (uint16_t)(rdl(z, (segb + off) & 0xFFFFF) | rdl(z, (segb + (uint16_t)(off + 1)) & 0xFFFFF) << 8);
}
static inline void wr8(x86 *z, uint32_t segb, uint16_t off, uint8_t v) {
    wrl(z, (segb + off) & 0xFFFFF, v);
}
static inline void wr16(x86 *z, uint32_t segb, uint16_t off, uint16_t v) {
    wrl(z, (segb + off) & 0xFFFFF, (uint8_t)v);
    wrl(z, (segb + (uint16_t)(off + 1)) & 0xFFFFF, (uint8_t)(v >> 8));
}

static inline uint8_t in8(x86 *z, uint16_t p) { return z->port_in(z, p); }
static inline uint16_t in16(x86 *z, uint16_t p) {
    uint8_t lo = z->port_in(z, p);
    return (uint16_t)(lo | z->port_in(z, (uint16_t)(p + 1)) << 8);
}
static inline void out8(x86 *z, uint16_t p, uint8_t v) { z->port_out(z, p, v); }
static inline void out16(x86 *z, uint16_t p, uint16_t v) {
    z->port_out(z, p, (uint8_t)v);
    z->port_out(z, (uint16_t)(p + 1), (uint8_t)(v >> 8));
}

static inline void push16(x86 *z, uint16_t v) {
    z->r[SP] = (uint16_t)(z->r[SP] - 2);
    wr16(z, SEGB(z, SS), z->r[SP], v);
}
static inline uint16_t pop16(x86 *z) {
    uint16_t v = rd16(z, SEGB(z, SS), z->r[SP]);
    z->r[SP] = (uint16_t)(z->r[SP] + 2);
    return v;
}

// ---------------------------------------------------------------------------
// Flags

static inline int parity(unsigned v) { return !((0x6996 >> ((v ^ (v >> 4)) & 0xF)) & 1); }
static inline void setf(x86 *z, uint16_t mask, int on) {
    if (on) z->flags |= mask; else z->flags &= (uint16_t)~mask;
}
static inline void szp8(x86 *z, uint8_t r) {
    z->flags &= (uint16_t)~(F_SF | F_ZF | F_PF);
    if (r & 0x80) z->flags |= F_SF;
    if (!r) z->flags |= F_ZF;
    if (parity(r)) z->flags |= F_PF;
}
static inline void szp16(x86 *z, uint16_t r) {
    z->flags &= (uint16_t)~(F_SF | F_ZF | F_PF);
    if (r & 0x8000) z->flags |= F_SF;
    if (!r) z->flags |= F_ZF;
    if (parity(r & 0xFF)) z->flags |= F_PF;
}

static inline uint8_t add8(x86 *z, uint8_t a, uint8_t b, int c) {
    unsigned r = (unsigned)a + b + c;
    uint8_t v = (uint8_t)r;
    z->flags &= (uint16_t)~(F_CF | F_AF | F_OF);
    if (r > 0xFF) z->flags |= F_CF;
    if ((a ^ b ^ r) & 0x10) z->flags |= F_AF;
    if ((a ^ v) & (b ^ v) & 0x80) z->flags |= F_OF;
    szp8(z, v);
    return v;
}
static inline uint16_t add16(x86 *z, uint16_t a, uint16_t b, int c) {
    unsigned r = (unsigned)a + b + c;
    uint16_t v = (uint16_t)r;
    z->flags &= (uint16_t)~(F_CF | F_AF | F_OF);
    if (r > 0xFFFF) z->flags |= F_CF;
    if ((a ^ b ^ r) & 0x10) z->flags |= F_AF;
    if ((a ^ v) & (b ^ v) & 0x8000) z->flags |= F_OF;
    szp16(z, v);
    return v;
}
static inline uint8_t sub8(x86 *z, uint8_t a, uint8_t b, int c) {
    unsigned r = (unsigned)a - b - c;
    uint8_t v = (uint8_t)r;
    z->flags &= (uint16_t)~(F_CF | F_AF | F_OF);
    if ((unsigned)a < (unsigned)b + c) z->flags |= F_CF;
    if ((a ^ b ^ r) & 0x10) z->flags |= F_AF;
    if ((a ^ b) & (a ^ v) & 0x80) z->flags |= F_OF;
    szp8(z, v);
    return v;
}
static inline uint16_t sub16(x86 *z, uint16_t a, uint16_t b, int c) {
    unsigned r = (unsigned)a - b - c;
    uint16_t v = (uint16_t)r;
    z->flags &= (uint16_t)~(F_CF | F_AF | F_OF);
    if ((unsigned)a < (unsigned)b + c) z->flags |= F_CF;
    if ((a ^ b ^ r) & 0x10) z->flags |= F_AF;
    if ((a ^ b) & (a ^ v) & 0x8000) z->flags |= F_OF;
    szp16(z, v);
    return v;
}
static inline uint8_t logic8(x86 *z, uint8_t v) {
    z->flags &= (uint16_t)~(F_CF | F_OF | F_AF);
    szp8(z, v);
    return v;
}
static inline uint16_t logic16(x86 *z, uint16_t v) {
    z->flags &= (uint16_t)~(F_CF | F_OF | F_AF);
    szp16(z, v);
    return v;
}
#define CF_IN(z) ((z)->flags & F_CF ? 1 : 0)

// ALU by number (/0 add, or, adc, sbb, and, sub, xor, cmp)
static inline uint8_t alu8(x86 *z, int op, uint8_t a, uint8_t b) {
    switch (op) {
    case 0: return add8(z, a, b, 0);
    case 1: return logic8(z, a | b);
    case 2: return add8(z, a, b, CF_IN(z));
    case 3: return sub8(z, a, b, CF_IN(z));
    case 4: return logic8(z, a & b);
    case 5: return sub8(z, a, b, 0);
    case 6: return logic8(z, a ^ b);
    default: sub8(z, a, b, 0); return a;
    }
}
static inline uint16_t alu16(x86 *z, int op, uint16_t a, uint16_t b) {
    switch (op) {
    case 0: return add16(z, a, b, 0);
    case 1: return logic16(z, a | b);
    case 2: return add16(z, a, b, CF_IN(z));
    case 3: return sub16(z, a, b, CF_IN(z));
    case 4: return logic16(z, a & b);
    case 5: return sub16(z, a, b, 0);
    case 6: return logic16(z, a ^ b);
    default: sub16(z, a, b, 0); return a;
    }
}

static inline uint8_t inc8(x86 *z, uint8_t a) {
    uint16_t cf = z->flags & F_CF;
    uint8_t v = add8(z, a, 1, 0);
    z->flags = (uint16_t)((z->flags & ~F_CF) | cf);
    return v;
}
static inline uint8_t dec8(x86 *z, uint8_t a) {
    uint16_t cf = z->flags & F_CF;
    uint8_t v = sub8(z, a, 1, 0);
    z->flags = (uint16_t)((z->flags & ~F_CF) | cf);
    return v;
}
static inline uint16_t inc16(x86 *z, uint16_t a) {
    uint16_t cf = z->flags & F_CF;
    uint16_t v = add16(z, a, 1, 0);
    z->flags = (uint16_t)((z->flags & ~F_CF) | cf);
    return v;
}
static inline uint16_t dec16(x86 *z, uint16_t a) {
    uint16_t cf = z->flags & F_CF;
    uint16_t v = sub16(z, a, 1, 0);
    z->flags = (uint16_t)((z->flags & ~F_CF) | cf);
    return v;
}

// Shifts and rotates (/0 rol, ror, rcl, rcr, shl, shr, setmo, sar).
// bits: 8 or 16. count already masked as the 8086 does (not at all).
static inline unsigned shift(x86 *z, int op, unsigned v, unsigned count, int bits) {
    unsigned msb = 1u << (bits - 1), mask = (bits == 8) ? 0xFF : 0xFFFF;
    if (!count) return v;
    unsigned cf = CF_IN(z);
    unsigned i;
    switch (op) {
    case 0:
        for (i = 0; i < count; i++) { cf = (v & msb) ? 1 : 0; v = ((v << 1) | cf) & mask; }
        setf(z, F_CF, cf);
        setf(z, F_OF, ((v & msb) ? 1 : 0) ^ cf);
        break;
    case 1:
        for (i = 0; i < count; i++) { cf = v & 1; v = (v >> 1) | (cf ? msb : 0); }
        setf(z, F_CF, cf);
        setf(z, F_OF, ((v ^ (v << 1)) & msb) != 0);
        break;
    case 2:
        for (i = 0; i < count; i++) { unsigned out = (v & msb) ? 1 : 0; v = ((v << 1) | cf) & mask; cf = out; }
        setf(z, F_CF, cf);
        setf(z, F_OF, ((v & msb) ? 1 : 0) ^ cf);
        break;
    case 3:
        for (i = 0; i < count; i++) { unsigned out = v & 1; v = (v >> 1) | (cf ? msb : 0); cf = out; }
        setf(z, F_CF, cf);
        setf(z, F_OF, ((v ^ (v << 1)) & msb) != 0);
        break;
    case 4: {
        for (i = 0; i < count; i++) { cf = (v & msb) ? 1 : 0; v = (v << 1) & mask; }
        setf(z, F_CF, cf);
        setf(z, F_OF, ((v & msb) ? 1 : 0) ^ cf);
        if (bits == 8) szp8(z, (uint8_t)v); else szp16(z, (uint16_t)v);
        setf(z, F_AF, 0);
        break;
    }
    case 6:  // undocumented SETMO: all ones
        v = mask;
        z->flags &= (uint16_t)~(F_CF | F_OF | F_AF);
        if (bits == 8) szp8(z, (uint8_t)v); else szp16(z, (uint16_t)v);
        break;
    case 5: {
        unsigned orig = v;
        for (i = 0; i < count; i++) { cf = v & 1; v >>= 1; }
        setf(z, F_CF, cf);
        setf(z, F_OF, count == 1 ? (orig & msb) != 0 : 0);
        if (bits == 8) szp8(z, (uint8_t)v); else szp16(z, (uint16_t)v);
        setf(z, F_AF, 0);
        break;
    }
    default: {
        for (i = 0; i < count; i++) { cf = v & 1; v = (v >> 1) | (v & msb); }
        setf(z, F_CF, cf);
        setf(z, F_OF, 0);
        if (bits == 8) szp8(z, (uint8_t)v); else szp16(z, (uint16_t)v);
        setf(z, F_AF, 0);
        break;
    }
    }
    return v;
}

// ---------------------------------------------------------------------------
// Control transfer

#define FLAGS_FIXED(z) ((z)->model ? 0x0002 : 0xF002)
static inline void x86_interrupt(x86 *z, int n) {
    push16(z, (uint16_t)(z->flags | FLAGS_FIXED(z)));
    push16(z, z->sreg[CS]);
    push16(z, z->ip);
    z->flags &= (uint16_t)~(F_IF | F_TF);
    z->ip = rd16(z, 0, (uint16_t)(n * 4));
    z->sreg[CS] = rd16(z, 0, (uint16_t)(n * 4 + 2));
    z->cyc += 51;
}

// Divide error: on the 8086 the pushed return address is the next instruction.
static inline void div_error(x86 *z) {
    x86_interrupt(z, 0);
    z->redirected = 1;
}

static inline void mul8(x86 *z, uint8_t b, int sign) {
    uint16_t r;
    if (sign) {
        r = (uint16_t)((int16_t)(int8_t)(uint8_t)z->r[AX] * (int8_t)b);
        int fits = (int16_t)r == (int8_t)(uint8_t)r;
        setf(z, F_CF | F_OF, !fits);
    } else {
        r = (uint16_t)((uint8_t)z->r[AX] * b);
        setf(z, F_CF | F_OF, (r >> 8) != 0);
    }
    z->r[AX] = r;
    szp8(z, (uint8_t)(r >> 8));
    setf(z, F_ZF, 0);
}
static inline void mul16(x86 *z, uint16_t b, int sign) {
    uint32_t r;
    if (sign) {
        int32_t s = (int32_t)(int16_t)z->r[AX] * (int16_t)b;
        r = (uint32_t)s;
        setf(z, F_CF | F_OF, s != (int16_t)s);
    } else {
        r = (uint32_t)z->r[AX] * b;
        setf(z, F_CF | F_OF, (r >> 16) != 0);
    }
    z->r[AX] = (uint16_t)r;
    z->r[DX] = (uint16_t)(r >> 16);
    szp16(z, (uint16_t)(r >> 16));
    setf(z, F_ZF, 0);
}
// rep: a REP prefix makes the 8086 negate an IDIV quotient.
static inline void div8(x86 *z, uint8_t b, int sign, int rep) {
    uint16_t a = z->r[AX];
    if (!b) { div_error(z); return; }
    if (sign) {
        int q = (int16_t)a / (int8_t)b, m = (int16_t)a % (int8_t)b;
        if (q > 127 || q < -127) { div_error(z); return; }
        if (rep) q = -q;
        z->r[AX] = (uint16_t)((uint8_t)q | (uint8_t)m << 8);
    } else {
        unsigned q = a / b, m = a % b;
        if (q > 0xFF) { div_error(z); return; }
        z->r[AX] = (uint16_t)(q | m << 8);
    }
}
static inline void div16(x86 *z, uint16_t b, int sign, int rep) {
    uint32_t a = (uint32_t)z->r[DX] << 16 | z->r[AX];
    if (!b) { div_error(z); return; }
    if (sign) {
        int32_t sa = (int32_t)a;
        int32_t q = sa / (int16_t)b, m = sa % (int16_t)b;
        if (q > 32767 || q < -32767) { div_error(z); return; }
        if (rep) q = -q;
        z->r[AX] = (uint16_t)q;
        z->r[DX] = (uint16_t)m;
    } else {
        uint32_t q = a / b, m = a % b;
        if (q > 0xFFFF) { div_error(z); return; }
        z->r[AX] = (uint16_t)q;
        z->r[DX] = (uint16_t)m;
    }
}

// ---------------------------------------------------------------------------
// BCD

static inline void op_daa(x86 *z) {
    uint8_t al = (uint8_t)z->r[AX], old = al;
    int cf = CF_IN(z), af = (z->flags & F_AF) != 0;
    int limit = af ? 0x9F : 0x99;  // 8086 quirk
    if ((al & 0x0F) > 9 || af) { al = (uint8_t)(al + 6); af = 1; } else af = 0;
    if (old > limit || cf) { al = (uint8_t)(al + 0x60); cf = 1; } else cf = 0;
    B8(z, 0) = al;
    szp8(z, al);
    setf(z, F_AF, af);
    setf(z, F_CF, cf);
}
static inline void op_das(x86 *z) {
    uint8_t al = (uint8_t)z->r[AX], old = al;
    int cf = CF_IN(z), af = (z->flags & F_AF) != 0;
    int limit = af ? 0x9F : 0x99;  // 8086 quirk
    if ((al & 0x0F) > 9 || af) { al = (uint8_t)(al - 6); af = 1; } else af = 0;
    if (old > limit || cf) { al = (uint8_t)(al - 0x60); cf = 1; } else cf = 0;
    B8(z, 0) = al;
    szp8(z, al);
    setf(z, F_AF, af);
    setf(z, F_CF, cf);
}
static inline void op_aaa(x86 *z, int sub) {
    uint8_t al = (uint8_t)z->r[AX];
    if ((al & 0x0F) > 9 || (z->flags & F_AF)) {
        if (sub) { z->r[AX] = (uint16_t)(z->r[AX] - 6); B8(z, 4) = (uint8_t)(B8(z, 4) - 1); }
        else { z->r[AX] = (uint16_t)(z->r[AX] + 0x106); }
        z->flags |= F_AF | F_CF;
    } else {
        z->flags &= (uint16_t)~(F_AF | F_CF);
    }
    B8(z, 0) &= 0x0F;
}
static inline void op_aam(x86 *z, uint8_t base) {
    if (!base) { div_error(z); return; }
    uint8_t al = (uint8_t)z->r[AX];
    B8(z, 4) = (uint8_t)(al / base);
    B8(z, 0) = (uint8_t)(al % base);
    szp8(z, B8(z, 0));
}
static inline void op_aad(x86 *z, uint8_t base) {
    uint8_t al = (uint8_t)(B8(z, 0) + B8(z, 4) * base);
    z->r[AX] = al;
    szp8(z, al);
}

// ---------------------------------------------------------------------------
// String instructions. seg: source segment base (overridable); rep: 0, 0xF2,
// 0xF3. Run to completion.

static inline int dstep(x86 *z, int size) { return (z->flags & F_DF) ? -size : size; }

static inline void op_movs(x86 *z, int size, int rep, uint32_t seg) {
    int d = dstep(z, size);
    if (rep && !z->r[CX]) return;
    do {
        if (size == 1) wr8(z, SEGB(z, ES), z->r[DI], rd8(z, seg, z->r[SI]));
        else wr16(z, SEGB(z, ES), z->r[DI], rd16(z, seg, z->r[SI]));
        z->r[SI] = (uint16_t)(z->r[SI] + d);
        z->r[DI] = (uint16_t)(z->r[DI] + d);
        z->cyc += 17;
        if (rep) z->r[CX]--;
    } while (rep && z->r[CX]);
}
static inline void op_stos(x86 *z, int size, int rep) {
    int d = dstep(z, size);
    if (rep && !z->r[CX]) return;
    do {
        if (size == 1) wr8(z, SEGB(z, ES), z->r[DI], (uint8_t)z->r[AX]);
        else wr16(z, SEGB(z, ES), z->r[DI], z->r[AX]);
        z->r[DI] = (uint16_t)(z->r[DI] + d);
        z->cyc += 10;
        if (rep) z->r[CX]--;
    } while (rep && z->r[CX]);
}
static inline void op_lods(x86 *z, int size, int rep, uint32_t seg) {
    int d = dstep(z, size);
    if (rep && !z->r[CX]) return;
    do {
        if (size == 1) B8(z, 0) = rd8(z, seg, z->r[SI]);
        else z->r[AX] = rd16(z, seg, z->r[SI]);
        z->r[SI] = (uint16_t)(z->r[SI] + d);
        z->cyc += 13;
        if (rep) z->r[CX]--;
    } while (rep && z->r[CX]);
}
static inline void op_cmps(x86 *z, int size, int rep, uint32_t seg) {
    int d = dstep(z, size);
    if (rep && !z->r[CX]) return;
    do {
        if (size == 1) sub8(z, rd8(z, seg, z->r[SI]), rd8(z, SEGB(z, ES), z->r[DI]), 0);
        else sub16(z, rd16(z, seg, z->r[SI]), rd16(z, SEGB(z, ES), z->r[DI]), 0);
        z->r[SI] = (uint16_t)(z->r[SI] + d);
        z->r[DI] = (uint16_t)(z->r[DI] + d);
        z->cyc += 22;
        if (rep) {
            z->r[CX]--;
            if (rep == 0xF3 && !(z->flags & F_ZF)) break;
            if (rep == 0xF2 && (z->flags & F_ZF)) break;
        }
    } while (rep && z->r[CX]);
}
static inline void op_scas(x86 *z, int size, int rep) {
    int d = dstep(z, size);
    if (rep && !z->r[CX]) return;
    do {
        if (size == 1) sub8(z, (uint8_t)z->r[AX], rd8(z, SEGB(z, ES), z->r[DI]), 0);
        else sub16(z, z->r[AX], rd16(z, SEGB(z, ES), z->r[DI]), 0);
        z->r[DI] = (uint16_t)(z->r[DI] + d);
        z->cyc += 15;
        if (rep) {
            z->r[CX]--;
            if (rep == 0xF3 && !(z->flags & F_ZF)) break;
            if (rep == 0xF2 && (z->flags & F_ZF)) break;
        }
    } while (rep && z->r[CX]);
}

// Conditions for Jcc (low nibble of 0x70-0x7F)
static inline int cond(x86 *z, int c) {
    uint16_t f = z->flags;
    int r;
    switch (c >> 1) {
    case 0: r = (f & F_OF) != 0; break;
    case 1: r = (f & F_CF) != 0; break;
    case 2: r = (f & F_ZF) != 0; break;
    case 3: r = (f & (F_CF | F_ZF)) != 0; break;
    case 4: r = (f & F_SF) != 0; break;
    case 5: r = (f & F_PF) != 0; break;
    case 6: r = ((f & F_SF) != 0) != ((f & F_OF) != 0); break;
    default: r = (f & F_ZF) || (((f & F_SF) != 0) != ((f & F_OF) != 0)); break;
    }
    return (c & 1) ? !r : r;
}

static inline void load_flags(x86 *z, uint16_t v) {
    z->flags = (uint16_t)((v & 0x0FD5) | FLAGS_FIXED(z));
}

// ---------------------------------------------------------------------------
// 80186 / 80286 additions

// Faults on the 286 return to the faulting instruction.
static inline void fault_at(x86 *z, int n, uint16_t ip) {
    z->ip = ip;
    x86_interrupt(z, n);
    z->redirected = 1;
}
static inline void op_pusha(x86 *z) {
    uint16_t sp = z->r[SP];
    push16(z, z->r[AX]); push16(z, z->r[CX]); push16(z, z->r[DX]); push16(z, z->r[BX]);
    push16(z, sp); push16(z, z->r[BP]); push16(z, z->r[SI]); push16(z, z->r[DI]);
}
static inline void op_popa(x86 *z) {
    z->r[DI] = pop16(z); z->r[SI] = pop16(z); z->r[BP] = pop16(z); (void)pop16(z);
    z->r[BX] = pop16(z); z->r[DX] = pop16(z); z->r[CX] = pop16(z); z->r[AX] = pop16(z);
}
static inline uint16_t imul3(x86 *z, uint16_t a, uint16_t b) {
    int32_t r = (int32_t)(int16_t)a * (int16_t)b;
    setf(z, F_CF | F_OF, r != (int16_t)r);
    return (uint16_t)r;
}
static inline void op_enter(x86 *z, uint16_t size, uint8_t level) {
    level &= 31;
    push16(z, z->r[BP]);
    uint16_t frame = z->r[SP];
    if (level) {
        for (int i = 1; i < level; i++) { z->r[BP] = (uint16_t)(z->r[BP] - 2); push16(z, rd16(z, SEGB(z, SS), z->r[BP])); }
        push16(z, frame);
    }
    z->r[BP] = frame;
    z->r[SP] = (uint16_t)(z->r[SP] - size);
}
static inline void op_leave(x86 *z) {
    z->r[SP] = z->r[BP];
    z->r[BP] = pop16(z);
}
static inline void op_ins(x86 *z, int size, int rep) {
    int d = dstep(z, size);
    if (rep && !z->r[CX]) return;
    do {
        if (size == 1) wr8(z, SEGB(z, ES), z->r[DI], in8(z, z->r[DX]));
        else wr16(z, SEGB(z, ES), z->r[DI], in16(z, z->r[DX]));
        z->r[DI] = (uint16_t)(z->r[DI] + d);
        z->cyc += 8;
        if (rep) z->r[CX]--;
    } while (rep && z->r[CX]);
}
static inline void op_outs(x86 *z, int size, int rep, uint32_t seg) {
    int d = dstep(z, size);
    if (rep && !z->r[CX]) return;
    do {
        if (size == 1) out8(z, z->r[DX], rd8(z, seg, z->r[SI]));
        else out16(z, z->r[DX], rd16(z, seg, z->r[SI]));
        z->r[SI] = (uint16_t)(z->r[SI] + d);
        z->cyc += 8;
        if (rep) z->r[CX]--;
    } while (rep && z->r[CX]);
}
#endif
