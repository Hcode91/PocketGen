// Sharp SM83 (Game Boy CPU) runtime shared by the interpreter (sm83.c) and
// recompiled code: CPU state and the helpers instruction bodies call. Embedded
// into recompiled code, so it must compile with TinyCC without system headers.
// Written for PocketGen from the Pan Docs and checked against the SM83
// SingleStepTests.
#ifndef PG_SM83RT_H
#define PG_SM83RT_H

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

#define GF_Z 0x80
#define GF_N 0x40
#define GF_H 0x20
#define GF_C 0x10

typedef struct sm83 {
    uint8_t a, f, b, c, d, e, h, l;
    uint16_t sp, pc;
    uint8_t ime;              // interrupt master enable
    uint8_t ei_delay;         // EI: IME turns on after the next instruction
    uint8_t halted;
    uint8_t ie, iflag;        // $FFFF and $FF0F, kept here so interrupt checks are cheap
    uint16_t rombank;         // bank at $4000-$7FFF (the board keeps it current)
    unsigned long cyc;        // T-states
    void *userdata;
    uint8_t (*read)(void *u, uint16_t a);
    void (*write)(void *u, uint16_t a, uint8_t v);
} sm83;

#define GCYC(z, n) ((z)->cyc += (unsigned long)(n))

static inline uint8_t grd(sm83 *z, uint16_t a) { return z->read(z->userdata, a); }
static inline void gwr(sm83 *z, uint16_t a, uint8_t v) { z->write(z->userdata, a, v); }
static inline uint16_t grd16(sm83 *z, uint16_t a) { uint8_t lo = grd(z, a); return (uint16_t)(lo | grd(z, (uint16_t)(a + 1)) << 8); }
static inline void gwr16(sm83 *z, uint16_t a, uint16_t v) { gwr(z, a, (uint8_t)v); gwr(z, (uint16_t)(a + 1), (uint8_t)(v >> 8)); }
static inline void gpush(sm83 *z, uint16_t v) {
    z->sp = (uint16_t)(z->sp - 1); gwr(z, z->sp, (uint8_t)(v >> 8));
    z->sp = (uint16_t)(z->sp - 1); gwr(z, z->sp, (uint8_t)v);
}
static inline uint16_t gpop(sm83 *z) {
    uint8_t lo = grd(z, z->sp); z->sp = (uint16_t)(z->sp + 1);
    uint8_t hi = grd(z, z->sp); z->sp = (uint16_t)(z->sp + 1);
    return (uint16_t)(lo | hi << 8);
}

#define GBC(z) ((uint16_t)((z)->b << 8 | (z)->c))
#define GDE(z) ((uint16_t)((z)->d << 8 | (z)->e))
#define GHL(z) ((uint16_t)((z)->h << 8 | (z)->l))
#define GAF(z) ((uint16_t)((z)->a << 8 | (z)->f))
static inline void gset_bc(sm83 *z, uint16_t v) { z->b = (uint8_t)(v >> 8); z->c = (uint8_t)v; }
static inline void gset_de(sm83 *z, uint16_t v) { z->d = (uint8_t)(v >> 8); z->e = (uint8_t)v; }
static inline void gset_hl(sm83 *z, uint16_t v) { z->h = (uint8_t)(v >> 8); z->l = (uint8_t)v; }
static inline void gset_af(sm83 *z, uint16_t v) { z->a = (uint8_t)(v >> 8); z->f = (uint8_t)(v & 0xF0); }

// --- ALU ----------------------------------------------------------------------

static inline void g_add(sm83 *z, uint8_t v, int carry) {
    int c = carry && (z->f & GF_C) ? 1 : 0;
    int r = z->a + v + c;
    uint8_t f = 0;
    if (!(uint8_t)r) f |= GF_Z;
    if (((z->a & 15) + (v & 15) + c) > 15) f |= GF_H;
    if (r > 255) f |= GF_C;
    z->a = (uint8_t)r;
    z->f = f;
}
static inline uint8_t g_subv(sm83 *z, uint8_t v, int carry) {
    int c = carry && (z->f & GF_C) ? 1 : 0;
    int r = z->a - v - c;
    uint8_t f = GF_N;
    if (!(uint8_t)r) f |= GF_Z;
    if (((z->a & 15) - (v & 15) - c) < 0) f |= GF_H;
    if (r < 0) f |= GF_C;
    z->f = f;
    return (uint8_t)r;
}
static inline void g_sub(sm83 *z, uint8_t v, int carry) { z->a = g_subv(z, v, carry); }
static inline void g_cp(sm83 *z, uint8_t v) { (void)g_subv(z, v, 0); }
static inline void g_and(sm83 *z, uint8_t v) { z->a &= v; z->f = (uint8_t)((z->a ? 0 : GF_Z) | GF_H); }
static inline void g_xor(sm83 *z, uint8_t v) { z->a ^= v; z->f = (uint8_t)(z->a ? 0 : GF_Z); }
static inline void g_or(sm83 *z, uint8_t v) { z->a |= v; z->f = (uint8_t)(z->a ? 0 : GF_Z); }
static inline uint8_t g_inc(sm83 *z, uint8_t v) {
    uint8_t r = (uint8_t)(v + 1);
    z->f = (uint8_t)((z->f & GF_C) | (r ? 0 : GF_Z) | ((v & 15) == 15 ? GF_H : 0));
    return r;
}
static inline uint8_t g_dec(sm83 *z, uint8_t v) {
    uint8_t r = (uint8_t)(v - 1);
    z->f = (uint8_t)((z->f & GF_C) | GF_N | (r ? 0 : GF_Z) | ((v & 15) == 0 ? GF_H : 0));
    return r;
}
static inline void g_add_hl(sm83 *z, uint16_t v) {
    uint16_t hl = GHL(z);
    uint32_t r = (uint32_t)hl + v;
    z->f = (uint8_t)((z->f & GF_Z) | (((hl & 0xFFF) + (v & 0xFFF)) > 0xFFF ? GF_H : 0) | (r > 0xFFFF ? GF_C : 0));
    gset_hl(z, (uint16_t)r);
}
// SP + signed byte, flags from the low byte (ADD SP,e and LD HL,SP+e)
static inline uint16_t g_sp_plus(sm83 *z, uint8_t e) {
    uint16_t sp = z->sp;
    z->f = (uint8_t)((((sp & 15) + (e & 15)) > 15 ? GF_H : 0) | (((sp & 0xFF) + e) > 0xFF ? GF_C : 0));
    return (uint16_t)(sp + (int8_t)e);
}
static inline void g_daa(sm83 *z) {
    int a = z->a;
    uint8_t f = z->f;
    if (!(f & GF_N)) {
        if ((f & GF_C) || a > 0x99) { a += 0x60; f |= GF_C; }
        if ((f & GF_H) || (a & 15) > 9) a += 6;
    } else {
        if (f & GF_C) a -= 0x60;
        if (f & GF_H) a -= 6;
    }
    z->a = (uint8_t)a;
    z->f = (uint8_t)((f & (GF_N | GF_C)) | (z->a ? 0 : GF_Z));
}

// --- rotates and shifts (CB group); fast forms (RLCA etc.) clear Z ------------

static inline uint8_t g_rot(sm83 *z, int kind, uint8_t v) {
    uint8_t r, c;
    switch (kind) {
    case 0: c = v >> 7; r = (uint8_t)(v << 1 | c); break;                              // RLC
    case 1: c = v & 1; r = (uint8_t)(v >> 1 | c << 7); break;                           // RRC
    case 2: c = v >> 7; r = (uint8_t)(v << 1 | ((z->f & GF_C) ? 1 : 0)); break;         // RL
    case 3: c = v & 1; r = (uint8_t)(v >> 1 | ((z->f & GF_C) ? 0x80 : 0)); break;       // RR
    case 4: c = v >> 7; r = (uint8_t)(v << 1); break;                                   // SLA
    case 5: c = v & 1; r = (uint8_t)((v >> 1) | (v & 0x80)); break;                     // SRA
    case 6: c = 0; r = (uint8_t)(v << 4 | v >> 4); break;                               // SWAP
    default: c = v & 1; r = (uint8_t)(v >> 1); break;                                   // SRL
    }
    z->f = (uint8_t)((r ? 0 : GF_Z) | (c ? GF_C : 0));
    return r;
}
static inline void g_bit(sm83 *z, int b, uint8_t v) {
    z->f = (uint8_t)((z->f & GF_C) | GF_H | ((v >> b) & 1 ? 0 : GF_Z));
}

// --- interrupts ---------------------------------------------------------------

static inline int sm83_irq_ready(sm83 *z) { return z->ime && (z->ie & z->iflag & 0x1F); }
static inline void sm83_take_irq(sm83 *z) {
    uint8_t p = z->ie & z->iflag & 0x1F;
    int n = 0;
    while (!(p & (1 << n))) n++;
    z->iflag &= (uint8_t)~(1 << n);
    z->ime = 0;
    z->halted = 0;
    gpush(z, z->pc);
    z->pc = (uint16_t)(0x40 + n * 8);
    GCYC(z, 20);
}
#endif
