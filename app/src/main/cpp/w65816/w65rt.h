// WDC 65C816 runtime shared by the interpreter (w65.c) and recompiled code:
// CPU state and the helpers instruction bodies call. Embedded into recompiled
// code, so it must compile with TinyCC without system headers. Written for
// PocketGen from the WDC datasheet and checked against the 65816
// SingleStepTests.
//
// Timing: the board's read and write callbacks add the cost of each bus
// access to `cyc` themselves (SNES memory has three speeds); an internal
// cycle adds `ioclk`. Recompiled code charges its instruction fetches from
// `romclk`, the cost of a ROM byte in each bank, so both paths count alike.
#ifndef PG_W65RT_H
#define PG_W65RT_H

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

#define W_C 0x01
#define W_Z 0x02
#define W_I 0x04
#define W_D 0x08
#define W_X 0x10  // 8-bit index registers (B in emulation mode)
#define W_M 0x20  // 8-bit accumulator and memory
#define W_V 0x40
#define W_N 0x80

typedef struct w65 {
    uint16_t a, x, y, s, d, pc;
    uint8_t dbr, pbr, p, e;
    uint8_t waiting, stopped;
    uint8_t nmi;               // NMI edge pending
    uint8_t irq;               // IRQ line held
    uint8_t ioclk;             // clocks per internal cycle
    uint8_t romclk[256];       // clocks per ROM byte, by bank
    unsigned long cyc;
    void *userdata;
    uint8_t (*read)(void *u, uint32_t a);
    void (*write)(void *u, uint32_t a, uint8_t v);
} w65;

static inline void wio(w65 *z) { z->cyc += z->ioclk; }
#define WF(z, bank, n) ((z)->cyc += (unsigned long)(n) * (z)->romclk[bank])
static inline uint8_t wrd(w65 *z, uint32_t a) { return z->read(z->userdata, a & 0xFFFFFF); }
static inline void wwr(w65 *z, uint32_t a, uint8_t v) { z->write(z->userdata, a & 0xFFFFFF, v); }

// Direct page: in emulation mode with DL = 0 the page wraps.
static inline uint16_t wdpa(w65 *z, unsigned off) {
    if (z->e && !(z->d & 0xFF)) return (uint16_t)(z->d | (off & 0xFF));
    return (uint16_t)(z->d + off);
}
static inline void wdl(w65 *z) { if (z->d & 0xFF) wio(z); }

// Stack. The plain forms stay in page 1 in emulation mode; the N forms (the
// 65816's own instructions) don't, and fix S up afterwards with wfixs.
static inline void wpush(w65 *z, uint8_t v) {
    wwr(z, z->s, v);
    if (z->e) z->s = (uint16_t)(0x100 | ((z->s - 1) & 0xFF)); else z->s = (uint16_t)(z->s - 1);
}
static inline uint8_t wpull(w65 *z) {
    if (z->e) z->s = (uint16_t)(0x100 | ((z->s + 1) & 0xFF)); else z->s = (uint16_t)(z->s + 1);
    return wrd(z, z->s);
}
static inline void wpushN(w65 *z, uint8_t v) { wwr(z, z->s, v); z->s = (uint16_t)(z->s - 1); }
static inline uint8_t wpullN(w65 *z) { z->s = (uint16_t)(z->s + 1); return wrd(z, z->s); }
static inline void wfixs(w65 *z) { if (z->e) z->s = (uint16_t)(0x100 | (z->s & 0xFF)); }

static inline void wsetp(w65 *z, uint8_t v) {
    if (z->e) v |= W_M | W_X;
    z->p = v;
    if (v & W_X) { z->x &= 0xFF; z->y &= 0xFF; }
}

static inline void wnz8(w65 *z, uint8_t v) { z->p = (uint8_t)((z->p & 0x7D) | (v & 0x80) | (v ? 0 : W_Z)); }
static inline void wnz16(w65 *z, uint16_t v) { z->p = (uint8_t)((z->p & 0x7D) | ((v >> 8) & 0x80) | (v ? 0 : W_Z)); }

// --- ALU ----------------------------------------------------------------------

static inline void w_adc8(w65 *z, uint8_t data) {
    int a = z->a & 0xFF, c = z->p & W_C, r;
    if (!(z->p & W_D)) r = a + data + c;
    else {
        r = (a & 0x0F) + (data & 0x0F) + c;
        if (r > 0x09) r += 0x06;
        c = r > 0x0F;
        r = (a & 0xF0) + (data & 0xF0) + (c << 4) + (r & 0x0F);
    }
    uint8_t p = (uint8_t)(z->p & ~(W_V | W_C | W_N | W_Z));
    if (~(a ^ data) & (a ^ r) & 0x80) p |= W_V;
    if ((z->p & W_D) && r > 0x9F) r += 0x60;
    if (r > 0xFF) p |= W_C;
    if (!(uint8_t)r) p |= W_Z;
    p |= (uint8_t)(r & 0x80);
    z->p = p;
    z->a = (uint16_t)((z->a & 0xFF00) | (uint8_t)r);
}
static inline void w_adc16(w65 *z, uint16_t data) {
    int a = z->a, c = z->p & W_C, r;
    if (!(z->p & W_D)) r = a + data + c;
    else {
        r = (a & 0x000F) + (data & 0x000F) + c;
        if (r > 0x0009) r += 0x0006;
        c = r > 0x000F;
        r = (a & 0x00F0) + (data & 0x00F0) + (c << 4) + (r & 0x000F);
        if (r > 0x009F) r += 0x0060;
        c = r > 0x00FF;
        r = (a & 0x0F00) + (data & 0x0F00) + (c << 8) + (r & 0x00FF);
        if (r > 0x09FF) r += 0x0600;
        c = r > 0x0FFF;
        r = (a & 0xF000) + (data & 0xF000) + (c << 12) + (r & 0x0FFF);
    }
    uint8_t p = (uint8_t)(z->p & ~(W_V | W_C | W_N | W_Z));
    if (~(a ^ data) & (a ^ r) & 0x8000) p |= W_V;
    if ((z->p & W_D) && r > 0x9FFF) r += 0x6000;
    if (r > 0xFFFF) p |= W_C;
    if (!(uint16_t)r) p |= W_Z;
    if (r & 0x8000) p |= W_N;
    z->p = p;
    z->a = (uint16_t)r;
}
static inline void w_sbc8(w65 *z, uint8_t data) {
    int a = z->a & 0xFF, c = z->p & W_C, r;
    data = (uint8_t)~data;
    if (!(z->p & W_D)) r = a + data + c;
    else {
        r = (a & 0x0F) + (data & 0x0F) + c;
        if (r <= 0x0F) r -= 0x06;
        c = r > 0x0F;
        r = (a & 0xF0) + (data & 0xF0) + (c << 4) + (r & 0x0F);
    }
    uint8_t p = (uint8_t)(z->p & ~(W_V | W_C | W_N | W_Z));
    if (~(a ^ data) & (a ^ r) & 0x80) p |= W_V;
    if ((z->p & W_D) && r <= 0xFF) r -= 0x60;
    if (r > 0xFF) p |= W_C;
    if (!(uint8_t)r) p |= W_Z;
    p |= (uint8_t)(r & 0x80);
    z->p = p;
    z->a = (uint16_t)((z->a & 0xFF00) | (uint8_t)r);
}
static inline void w_sbc16(w65 *z, uint16_t data) {
    int a = z->a, c = z->p & W_C, r;
    data = (uint16_t)~data;
    if (!(z->p & W_D)) r = a + data + c;
    else {
        r = (a & 0x000F) + (data & 0x000F) + c;
        if (r <= 0x000F) r -= 0x0006;
        c = r > 0x000F;
        r = (a & 0x00F0) + (data & 0x00F0) + (c << 4) + (r & 0x000F);
        if (r <= 0x00FF) r -= 0x0060;
        c = r > 0x00FF;
        r = (a & 0x0F00) + (data & 0x0F00) + (c << 8) + (r & 0x00FF);
        if (r <= 0x0FFF) r -= 0x0600;
        c = r > 0x0FFF;
        r = (a & 0xF000) + (data & 0xF000) + (c << 12) + (r & 0x0FFF);
    }
    uint8_t p = (uint8_t)(z->p & ~(W_V | W_C | W_N | W_Z));
    if (~(a ^ data) & (a ^ r) & 0x8000) p |= W_V;
    if ((z->p & W_D) && r <= 0xFFFF) r -= 0x6000;
    if (r > 0xFFFF) p |= W_C;
    if (!(uint16_t)r) p |= W_Z;
    if (r & 0x8000) p |= W_N;
    z->p = p;
    z->a = (uint16_t)r;
}
static inline void w_cmp8(w65 *z, uint8_t r, uint8_t v) {
    z->p = (uint8_t)((z->p & ~W_C) | (r >= v ? W_C : 0));
    wnz8(z, (uint8_t)(r - v));
}
static inline void w_cmp16(w65 *z, uint16_t r, uint16_t v) {
    z->p = (uint8_t)((z->p & ~W_C) | (r >= v ? W_C : 0));
    wnz16(z, (uint16_t)(r - v));
}
static inline void w_bit8(w65 *z, uint8_t v) {
    z->p = (uint8_t)((z->p & ~(W_N | W_V | W_Z)) | (v & 0xC0) | ((z->a & v & 0xFF) ? 0 : W_Z));
}
static inline void w_bit16(w65 *z, uint16_t v) {
    z->p = (uint8_t)((z->p & ~(W_N | W_V | W_Z)) | ((v >> 8) & 0xC0) | ((z->a & v) ? 0 : W_Z));
}
static inline void w_biti8(w65 *z, uint8_t v) { z->p = (uint8_t)((z->p & ~W_Z) | ((z->a & v & 0xFF) ? 0 : W_Z)); }
static inline void w_biti16(w65 *z, uint16_t v) { z->p = (uint8_t)((z->p & ~W_Z) | ((z->a & v) ? 0 : W_Z)); }

static inline void wsetc(w65 *z, int c) { z->p = (uint8_t)((z->p & ~W_C) | (c ? W_C : 0)); }
static inline uint8_t w_asl8(w65 *z, uint8_t v) { wsetc(z, v & 0x80); v = (uint8_t)(v << 1); wnz8(z, v); return v; }
static inline uint16_t w_asl16(w65 *z, uint16_t v) { wsetc(z, v & 0x8000); v = (uint16_t)(v << 1); wnz16(z, v); return v; }
static inline uint8_t w_lsr8(w65 *z, uint8_t v) { wsetc(z, v & 1); v = (uint8_t)(v >> 1); wnz8(z, v); return v; }
static inline uint16_t w_lsr16(w65 *z, uint16_t v) { wsetc(z, v & 1); v = (uint16_t)(v >> 1); wnz16(z, v); return v; }
static inline uint8_t w_rol8(w65 *z, uint8_t v) {
    int c = z->p & W_C; wsetc(z, v & 0x80); v = (uint8_t)(v << 1 | c); wnz8(z, v); return v;
}
static inline uint16_t w_rol16(w65 *z, uint16_t v) {
    int c = z->p & W_C; wsetc(z, v & 0x8000); v = (uint16_t)(v << 1 | c); wnz16(z, v); return v;
}
static inline uint8_t w_ror8(w65 *z, uint8_t v) {
    int c = z->p & W_C; wsetc(z, v & 1); v = (uint8_t)(v >> 1 | c << 7); wnz8(z, v); return v;
}
static inline uint16_t w_ror16(w65 *z, uint16_t v) {
    int c = z->p & W_C; wsetc(z, v & 1); v = (uint16_t)(v >> 1 | c << 15); wnz16(z, v); return v;
}
static inline uint8_t w_inc8(w65 *z, uint8_t v) { v++; wnz8(z, v); return v; }
static inline uint16_t w_inc16(w65 *z, uint16_t v) { v++; wnz16(z, v); return v; }
static inline uint8_t w_dec8(w65 *z, uint8_t v) { v--; wnz8(z, v); return v; }
static inline uint16_t w_dec16(w65 *z, uint16_t v) { v--; wnz16(z, v); return v; }
static inline uint8_t w_tsb8(w65 *z, uint8_t v) {
    z->p = (uint8_t)((z->p & ~W_Z) | ((z->a & v & 0xFF) ? 0 : W_Z)); return (uint8_t)(v | z->a);
}
static inline uint16_t w_tsb16(w65 *z, uint16_t v) {
    z->p = (uint8_t)((z->p & ~W_Z) | ((z->a & v) ? 0 : W_Z)); return (uint16_t)(v | z->a);
}
static inline uint8_t w_trb8(w65 *z, uint8_t v) {
    z->p = (uint8_t)((z->p & ~W_Z) | ((z->a & v & 0xFF) ? 0 : W_Z)); return (uint8_t)(v & ~z->a);
}
static inline uint16_t w_trb16(w65 *z, uint16_t v) {
    z->p = (uint8_t)((z->p & ~W_Z) | ((z->a & v) ? 0 : W_Z)); return (uint16_t)(v & ~z->a);
}

// --- interrupts and exceptions --------------------------------------------------

// BRK, COP and the hardware interrupts. `pc` is the address pushed.
static inline void w_interrupt(w65 *z, uint16_t vector, uint8_t pushed_p) {
    if (!z->e) wpush(z, z->pbr);
    wpush(z, (uint8_t)(z->pc >> 8));
    wpush(z, (uint8_t)z->pc);
    wpush(z, pushed_p);
    z->p = (uint8_t)((z->p | W_I) & ~W_D);
    uint16_t pc = wrd(z, vector);
    pc |= (uint16_t)(wrd(z, (uint16_t)(vector + 1)) << 8);
    z->pc = pc;
    z->pbr = 0;
}

static inline int w65_irq_ready(w65 *z) { return z->nmi || (z->irq && !(z->p & W_I)); }
static inline void w65_take_irq(w65 *z) {
    z->waiting = 0;
    wio(z);
    wio(z);
    if (z->nmi) {
        z->nmi = 0;
        w_interrupt(z, z->e ? 0xFFFA : 0xFFEA, z->e ? (uint8_t)(z->p & ~W_X) : z->p);
    } else {
        w_interrupt(z, z->e ? 0xFFFE : 0xFFEE, z->e ? (uint8_t)(z->p & ~W_X) : z->p);
    }
}
#endif
