// 68000 runtime shared by the interpreter (m68k.c) and recompiled code: CPU
// state and the helpers instruction bodies call. Embedded into recompiled code,
// so it must compile with TinyCC without system headers.
// Written for PocketGen.
#ifndef PG_M68KRT_H
#define PG_M68KRT_H

#ifdef PG_TCC
typedef unsigned char uint8_t;
typedef signed char int8_t;
typedef unsigned short uint16_t;
typedef short int16_t;
typedef unsigned int uint32_t;
typedef int int32_t;
typedef unsigned long long uint64_t;
typedef long long int64_t;
#else
#include <stdint.h>
#endif

#define SR_C 0x01
#define SR_V 0x02
#define SR_Z 0x04
#define SR_N 0x08
#define SR_X 0x10
#define SR_S 0x2000
#define SR_T 0x8000

typedef struct m68k {
    uint32_t d[8], a[8];      // a[7] is the active stack pointer
    uint32_t usp, ssp;        // the inactive one is kept here
    uint32_t pc;
    uint16_t sr;
    unsigned long cyc;
    void *userdata;
    uint8_t (*read8)(void *u, uint32_t a);
    uint16_t (*read16)(void *u, uint32_t a);
    void (*write8)(void *u, uint32_t a, uint8_t v);
    void (*write16)(void *u, uint32_t a, uint16_t v);
    int irq_level;            // interrupt priority level requested by the board (0-7)
    uint8_t stopped;          // STOP: waiting for an interrupt
    uint8_t redirected;       // an exception changed PC inside an instruction
    uint8_t addr_error;       // an odd word/long access happened (not modelled: flagged)
    uint8_t nmi_edge;         // level 7 seen
    uint32_t op_pc;           // address of the instruction being run
    // Boards with code in RAM: the bytes recompiled code was made from are
    // watched by the board; a changed one is marked in dirtymap and that
    // instruction goes back to the interpreter.
    uint8_t codemap_on;
    uint8_t *dirtymap;
    unsigned long dirty_count;
} m68k;

// --- memory -----------------------------------------------------------------

static inline uint8_t rd8(m68k *z, uint32_t a) { return z->read8(z->userdata, a & 0xFFFFFF); }
static inline uint16_t rd16(m68k *z, uint32_t a) {
    if (a & 1) z->addr_error = 1;
    return z->read16(z->userdata, a & 0xFFFFFE);
}
static inline uint32_t rd32(m68k *z, uint32_t a) {
    uint32_t hi = rd16(z, a);
    return hi << 16 | rd16(z, a + 2);
}
static inline void wr8(m68k *z, uint32_t a, uint8_t v) { z->write8(z->userdata, a & 0xFFFFFF, v); }
static inline void wr16(m68k *z, uint32_t a, uint16_t v) {
    if (a & 1) z->addr_error = 1;
    z->write16(z->userdata, a & 0xFFFFFE, v);
}
static inline void wr32(m68k *z, uint32_t a, uint32_t v) {
    wr16(z, a, (uint16_t)(v >> 16));
    wr16(z, a + 2, (uint16_t)v);
}

// Brief extension word index: (Dn or An, word or long) + 8-bit displacement.
static inline uint32_t ea_index(m68k *z, uint32_t base, uint16_t ext) {
    int r = (ext >> 12) & 7;
    uint32_t x = (ext & 0x8000) ? z->a[r] : z->d[r];
    if (!(ext & 0x0800)) x = (uint32_t)(int32_t)(int16_t)x;
    return base + x + (uint32_t)(int32_t)(int8_t)ext;
}

// --- registers by size ------------------------------------------------------

static inline void set_d8(m68k *z, int r, uint32_t v) { z->d[r] = (z->d[r] & 0xFFFFFF00u) | (v & 0xFF); }
static inline void set_d16(m68k *z, int r, uint32_t v) { z->d[r] = (z->d[r] & 0xFFFF0000u) | (v & 0xFFFF); }

// --- flags ------------------------------------------------------------------

static inline uint32_t msb_of(int bits) { return bits == 8 ? 0x80u : bits == 16 ? 0x8000u : 0x80000000u; }
static inline uint32_t mask_of(int bits) { return bits == 8 ? 0xFFu : bits == 16 ? 0xFFFFu : 0xFFFFFFFFu; }

static inline void set_nz(m68k *z, uint32_t r, int bits) {
    r &= mask_of(bits);
    z->sr &= (uint16_t)~(SR_N | SR_Z);
    if (r & msb_of(bits)) z->sr |= SR_N;
    if (!r) z->sr |= SR_Z;
}
// MOVE/AND/OR/EOR/NOT/CLR/TST...: N Z set, V C cleared, X kept
static inline uint32_t logic(m68k *z, uint32_t r, int bits) {
    z->sr &= (uint16_t)~(SR_V | SR_C);
    set_nz(z, r, bits);
    return r & mask_of(bits);
}

// d + s (+ x). sticky_z: ADDX/SUBX/NEGX only clear Z.
static inline uint32_t op_add(m68k *z, uint32_t d, uint32_t s, int x, int bits, int setx, int sticky_z) {
    uint32_t m = mask_of(bits), msb = msb_of(bits);
    d &= m; s &= m;
    uint64_t wide = (uint64_t)d + s + (unsigned)x;
    uint32_t r = (uint32_t)wide & m;
    int c = (wide >> bits) & 1;
    int v = ((~(d ^ s) & (d ^ r)) & msb) != 0;
    uint16_t keepz = z->sr & SR_Z;
    z->sr &= (uint16_t)~(SR_N | SR_Z | SR_V | SR_C | (setx ? SR_X : 0));
    if (r & msb) z->sr |= SR_N;
    if (sticky_z) { if (!r) z->sr |= keepz; }
    else if (!r) z->sr |= SR_Z;
    if (v) z->sr |= SR_V;
    if (c) z->sr |= SR_C | (setx ? SR_X : 0);
    return r;
}
// d - s (- x)
static inline uint32_t op_sub(m68k *z, uint32_t d, uint32_t s, int x, int bits, int setx, int sticky_z) {
    uint32_t m = mask_of(bits), msb = msb_of(bits);
    d &= m; s &= m;
    uint64_t wide = (uint64_t)d - s - (unsigned)x;
    uint32_t r = (uint32_t)wide & m;
    int c = (wide >> bits) & 1;
    int v = (((d ^ s) & (d ^ r)) & msb) != 0;
    uint16_t keepz = z->sr & SR_Z;
    z->sr &= (uint16_t)~(SR_N | SR_Z | SR_V | SR_C | (setx ? SR_X : 0));
    if (r & msb) z->sr |= SR_N;
    if (sticky_z) { if (!r) z->sr |= keepz; }
    else if (!r) z->sr |= SR_Z;
    if (v) z->sr |= SR_V;
    if (c) z->sr |= SR_C | (setx ? SR_X : 0);
    return r;
}
static inline void op_cmp(m68k *z, uint32_t d, uint32_t s, int bits) {
    uint16_t x = z->sr & SR_X;
    op_sub(z, d, s, 0, bits, 0, 0);
    z->sr = (uint16_t)((z->sr & ~SR_X) | x);
}
#define XBIT(z) (((z)->sr & SR_X) ? 1 : 0)

static inline int cond(m68k *z, int c) {
    uint16_t f = z->sr;
    int C = f & SR_C ? 1 : 0, V = f & SR_V ? 1 : 0, Z = f & SR_Z ? 1 : 0, N = f & SR_N ? 1 : 0;
    switch (c) {
    case 0: return 1;
    case 1: return 0;
    case 2: return !C && !Z;
    case 3: return C || Z;
    case 4: return !C;
    case 5: return C;
    case 6: return !Z;
    case 7: return Z;
    case 8: return !V;
    case 9: return V;
    case 10: return !N;
    case 11: return N;
    case 12: return N == V;
    case 13: return N != V;
    case 14: return !Z && N == V;
    default: return Z || N != V;
    }
}

// --- SR and exceptions ------------------------------------------------------

static inline void set_sr(m68k *z, uint16_t v) {
    v &= 0xA71F;
    int was_s = (z->sr & SR_S) != 0, now_s = (v & SR_S) != 0;
    if (was_s != now_s) {
        if (was_s) { z->ssp = z->a[7]; z->a[7] = z->usp; }
        else { z->usp = z->a[7]; z->a[7] = z->ssp; }
    }
    z->sr = v;
}

// Group 1/2 exception: push PC and SR on the supervisor stack, jump through
// the vector. pc: the address to return to.
static inline void m68k_exception(m68k *z, int vector, uint32_t pc) {
    uint16_t old = z->sr;
    set_sr(z, (uint16_t)((z->sr | SR_S) & ~SR_T));
    z->a[7] -= 4;
    wr32(z, z->a[7], pc);
    z->a[7] -= 2;
    wr16(z, z->a[7], old);
    z->pc = rd32(z, (uint32_t)vector * 4);
    z->cyc += 34;
    z->stopped = 0;
}
#define FAULT(z, vec, pc) do { m68k_exception((z), (vec), (pc)); (z)->redirected = 1; } while (0)
#define SUPERVISOR(z) (((z)->sr & SR_S) != 0)

// --- shifts and rotates -------------------------------------------------------
// kind: 0 AS, 1 LS, 2 ROX, 3 RO; left: 1 shift left. count: 0-63.

static inline uint32_t op_shift(m68k *z, int kind, int left, uint32_t v, int count, int bits) {
    uint32_t m = mask_of(bits), msb = msb_of(bits);
    v &= m;
    z->cyc += (unsigned long)(2 * count);
    uint16_t sr = z->sr;
    int x = (sr & SR_X) ? 1 : 0, c = 0, vflag = 0;
    if (count == 0) {
        z->sr &= (uint16_t)~(SR_V | SR_C);
        if (kind == 2 && x) z->sr |= SR_C;
        set_nz(z, v, bits);
        return v;
    }
    for (int i = 0; i < count; i++) {
        if (left) {
            int out = (v & msb) ? 1 : 0;
            uint32_t in = 0;
            if (kind == 2) in = (uint32_t)x;
            else if (kind == 3) in = (uint32_t)out;
            uint32_t nv = ((v << 1) | in) & m;
            if (kind == 0 && ((nv ^ v) & msb)) vflag = 1;
            v = nv;
            c = out;
            if (kind != 3) x = out;
        } else {
            int out = v & 1;
            uint32_t in = 0;
            if (kind == 0) in = v & msb;
            else if (kind == 2) in = x ? msb : 0;
            else if (kind == 3) in = out ? msb : 0;
            v = ((v >> 1) | in) & m;
            c = out;
            if (kind != 3) x = out;
        }
    }
    z->sr &= (uint16_t)~(SR_V | SR_C | SR_N | SR_Z | (kind != 3 ? SR_X : 0));
    if (c) z->sr |= SR_C;
    if (kind != 3 && x) z->sr |= SR_X;
    if (kind == 2) { if (x) z->sr |= SR_C; else z->sr &= (uint16_t)~SR_C; }
    if (vflag) z->sr |= SR_V;
    set_nz(z, v, bits);
    return v;
}

// --- multiply / divide ------------------------------------------------------

static inline uint32_t op_mul(m68k *z, uint32_t d, uint16_t s, int sign) {
    uint32_t r;
    if (sign) r = (uint32_t)((int32_t)(int16_t)d * (int32_t)(int16_t)s);
    else r = (uint32_t)(uint16_t)d * s;
    z->cyc += 70;
    logic(z, r, 32);
    return r;
}
// Returns 0 on divide by zero (caller raises the exception), else 1.
static inline int op_div(m68k *z, uint32_t *d, uint16_t s, int sign) {
    if (!s) return 0;
    z->cyc += sign ? 158 : 140;
    if (sign) {
        int32_t a = (int32_t)*d, b = (int16_t)s;
        int64_t q = (int64_t)a / b, r = (int64_t)a % b;
        if (q > 32767 || q < -32768) { z->sr = (uint16_t)((z->sr & ~SR_C) | SR_V); return 1; }
        *d = ((uint32_t)(uint16_t)r << 16) | (uint16_t)q;
        z->sr &= (uint16_t)~(SR_V | SR_C);
        set_nz(z, (uint32_t)q, 16);
    } else {
        uint32_t q = *d / s, r = *d % s;
        if (q > 0xFFFF) { z->sr = (uint16_t)((z->sr & ~SR_C) | SR_V); return 1; }
        *d = (r << 16) | q;
        z->sr &= (uint16_t)~(SR_V | SR_C);
        set_nz(z, q, 16);
    }
    return 1;
}

// --- BCD --------------------------------------------------------------------

// ABCD/SBCD including the 68000's undocumented V and out-of-range results
static inline uint8_t op_abcd(m68k *z, uint8_t d, uint8_t s) {
    uint16_t x = (uint16_t)XBIT(z);
    uint16_t lo = (uint16_t)((s & 0x0F) + (d & 0x0F) + x);
    uint16_t hi = (uint16_t)((s & 0xF0) + (d & 0xF0));
    uint16_t tmp = (uint16_t)(hi + lo), r = tmp;
    if (lo > 9) r = (uint16_t)(r + 6);
    int c = (r & 0x3F0) > 0x90;
    if (c) r = (uint16_t)(r + 0x60);
    z->sr &= (uint16_t)~(SR_X | SR_C | SR_V | SR_N);
    if (c) z->sr |= SR_X | SR_C;
    if (!(tmp & 0x80) && (r & 0x80)) z->sr |= SR_V;
    if (r & 0x80) z->sr |= SR_N;
    if (r & 0xFF) z->sr &= (uint16_t)~SR_Z;
    return (uint8_t)r;
}
static inline uint8_t op_sbcd(m68k *z, uint8_t d, uint8_t s) {
    uint16_t x = (uint16_t)XBIT(z);
    uint16_t lo = (uint16_t)((d & 0x0F) - (s & 0x0F) - x);
    uint16_t hi = (uint16_t)((d & 0xF0) - (s & 0xF0));
    uint16_t tmp = (uint16_t)(hi + lo), r = tmp;
    uint16_t bcd = 0;
    if (lo & 0xF0) { bcd = 6; r = (uint16_t)(r - 6); }
    if (((uint16_t)(d - s - x) & 0x100) > 0xFF) r = (uint16_t)(r - 0x60);
    int c = ((uint16_t)(d - s - bcd - x) & 0x300) > 0xFF;
    z->sr &= (uint16_t)~(SR_X | SR_C | SR_V | SR_N);
    if (c) z->sr |= SR_X | SR_C;
    if ((tmp & 0x80) && !(r & 0x80)) z->sr |= SR_V;
    if (r & 0x80) z->sr |= SR_N;
    if (r & 0xFF) z->sr &= (uint16_t)~SR_Z;
    return (uint8_t)r;
}

// --- MOVEM ------------------------------------------------------------------

static inline void movem_to_mem(m68k *z, uint16_t mask, uint32_t addr, int size, int predec, int an) {
    if (predec) {
        for (int i = 15; i >= 0; i--) {
            if (!(mask & (1u << (15 - i)))) continue;
            uint32_t v = i < 8 ? z->d[i] : z->a[i - 8];
            addr -= (uint32_t)size;
            if (size == 2) wr16(z, addr, (uint16_t)v); else wr32(z, addr, v);
            z->cyc += size == 2 ? 4 : 8;
        }
        z->a[an] = addr;
    } else {
        for (int i = 0; i < 16; i++) {
            if (!(mask & (1u << i))) continue;
            uint32_t v = i < 8 ? z->d[i] : z->a[i - 8];
            if (size == 2) wr16(z, addr, (uint16_t)v); else wr32(z, addr, v);
            addr += (uint32_t)size;
            z->cyc += size == 2 ? 4 : 8;
        }
    }
}
static inline uint32_t movem_to_reg(m68k *z, uint16_t mask, uint32_t addr, int size) {
    for (int i = 0; i < 16; i++) {
        if (!(mask & (1u << i))) continue;
        uint32_t v = size == 2 ? (uint32_t)(int32_t)(int16_t)rd16(z, addr) : rd32(z, addr);
        if (i < 8) z->d[i] = v; else z->a[i - 8] = v;
        addr += (uint32_t)size;
        z->cyc += size == 2 ? 4 : 8;
    }
    return addr;
}
#endif
