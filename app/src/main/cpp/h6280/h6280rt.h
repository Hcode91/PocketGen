// HuC6280 runtime shared by the interpreter (h6280.c) and recompiled code:
// CPU state and the helpers instruction bodies call. Embedded into recompiled
// code, so it must compile with TinyCC without system headers.
// Written for PocketGen; behaviour follows the HuC6280 as described by
// MAME's h6280.cpp (BSD-3-Clause, Bryan McPhail and others).
#ifndef PG_H6280RT_H
#define PG_H6280RT_H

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

#define HF_C 0x01
#define HF_Z 0x02
#define HF_I 0x04
#define HF_D 0x08
#define HF_B 0x10
#define HF_T 0x20
#define HF_V 0x40
#define HF_N 0x80

// interrupt request lines, in the IRQ status register's bit order
#define H_IRQ2 0x01
#define H_IRQ1 0x02
#define H_TIMER 0x04

typedef struct h6280 {
    uint16_t pc;
    uint8_t a, x, y, s, p;
    uint8_t mpr[8];
    uint8_t speed;            // clocks per cycle: 1 (CSH, 7.16 MHz) or 4 (CSL)
    uint8_t irq_lines;        // H_IRQ2 | H_IRQ1 | H_TIMER
    uint8_t irq_mask;         // same bits: 1 = disabled
    unsigned long cyc;        // 7.16 MHz clocks
    // direct pages: pointer to an 8 KB page for plain memory, NULL to call back
    uint8_t *rmap[256];
    uint8_t *wmap[256];
    uint8_t (*read)(void *u, uint32_t phys);
    void (*write)(void *u, uint32_t phys, uint8_t v);
    void *userdata;
} h6280;

#define HCYC(z, n) ((z)->cyc += (unsigned long)(n) * (z)->speed)

static inline uint8_t hrd(h6280 *z, uint16_t a) {
    uint8_t pg = z->mpr[a >> 13];
    uint8_t *m = z->rmap[pg];
    return m ? m[a & 0x1FFF] : z->read(z->userdata, (uint32_t)pg << 13 | (a & 0x1FFF));
}
static inline void hwr(h6280 *z, uint16_t a, uint8_t v) {
    uint8_t pg = z->mpr[a >> 13];
    uint8_t *m = z->wmap[pg];
    if (m) m[a & 0x1FFF] = v;
    else z->write(z->userdata, (uint32_t)pg << 13 | (a & 0x1FFF), v);
}
// zero page and stack live in the page mapped at $2000
static inline uint8_t hrdz(h6280 *z, uint8_t a) {
    uint8_t *m = z->rmap[z->mpr[1]];
    return m ? m[a] : z->read(z->userdata, (uint32_t)z->mpr[1] << 13 | a);
}
static inline void hwrz(h6280 *z, uint8_t a, uint8_t v) {
    uint8_t *m = z->wmap[z->mpr[1]];
    if (m) m[a] = v;
    else z->write(z->userdata, (uint32_t)z->mpr[1] << 13 | a, v);
}
static inline uint16_t hrdz16(h6280 *z, uint8_t a) { return (uint16_t)(hrdz(z, a) | hrdz(z, (uint8_t)(a + 1)) << 8); }
static inline uint16_t hrd16(h6280 *z, uint16_t a) { return (uint16_t)(hrd(z, a) | hrd(z, (uint16_t)(a + 1)) << 8); }

static inline void hpush(h6280 *z, uint8_t v) {
    uint8_t *m = z->wmap[z->mpr[1]];
    if (m) m[0x100 | z->s] = v;
    else z->write(z->userdata, (uint32_t)z->mpr[1] << 13 | 0x100 | z->s, v);
    z->s--;
}
static inline uint8_t hpull(h6280 *z) {
    z->s++;
    uint8_t *m = z->rmap[z->mpr[1]];
    return m ? m[0x100 | z->s] : z->read(z->userdata, (uint32_t)z->mpr[1] << 13 | 0x100 | z->s);
}

static inline uint8_t hnz(h6280 *z, uint8_t v) {
    z->p = (uint8_t)((z->p & ~(HF_N | HF_Z | HF_T)) | (v & HF_N) | (v ? 0 : HF_Z));
    return v;
}

// --- ALU ---------------------------------------------------------------------

static inline uint8_t h_add(h6280 *z, uint8_t a, uint8_t v) {
    int c = z->p & HF_C;
    if (z->p & HF_D) {
        int lo = (a & 0x0F) + (v & 0x0F) + c;
        int hi = (a & 0xF0) + (v & 0xF0);
        z->p &= (uint8_t)~HF_C;
        if (lo > 0x09) { hi += 0x10; lo += 0x06; }
        if (hi > 0x90) hi += 0x60;
        if (hi & 0xFF00) z->p |= HF_C;
        HCYC(z, 1);
        return (uint8_t)((lo & 0x0F) + (hi & 0xF0));
    }
    int sum = a + v + c;
    z->p &= (uint8_t)~(HF_V | HF_C);
    if (~(a ^ v) & (a ^ sum) & 0x80) z->p |= HF_V;
    if (sum & 0xFF00) z->p |= HF_C;
    return (uint8_t)sum;
}
static inline uint8_t h_sub(h6280 *z, uint8_t a, uint8_t v) {
    int c = (z->p & HF_C) ^ HF_C;
    int sum = a - v - c;
    if (z->p & HF_D) {
        int lo = (a & 0x0F) - (v & 0x0F) - c;
        int hi = (a & 0xF0) - (v & 0xF0);
        z->p &= (uint8_t)~HF_C;
        if (lo & 0xF0) lo -= 6;
        if (lo & 0x80) hi -= 0x10;
        if (hi & 0x0F00) hi -= 0x60;
        if ((sum & 0xFF00) == 0) z->p |= HF_C;
        HCYC(z, 1);
        return (uint8_t)((lo & 0x0F) + (hi & 0xF0));
    }
    z->p &= (uint8_t)~(HF_V | HF_C);
    if ((a ^ v) & (a ^ sum) & 0x80) z->p |= HF_V;
    if ((sum & 0xFF00) == 0) z->p |= HF_C;
    return (uint8_t)sum;
}

// ORA/AND/EOR/ADC/SBC: with T set they work on the zero-page byte at X
#define H_TOP(name, expr)                                                     \
    static inline void name(h6280 *z, uint8_t v) {                            \
        if (z->p & HF_T) {                                                    \
            z->p &= (uint8_t)~HF_T;                                           \
            uint8_t a = hrdz(z, z->x), r = (expr);                            \
            hwrz(z, z->x, hnz(z, r));                                         \
            HCYC(z, 3);                                                       \
        } else {                                                              \
            uint8_t a = z->a;                                                 \
            z->a = hnz(z, (expr));                                            \
        }                                                                     \
    }
H_TOP(h_ora, (uint8_t)(a | v))
H_TOP(h_and, (uint8_t)(a & v))
H_TOP(h_eor, (uint8_t)(a ^ v))
H_TOP(h_adc, h_add(z, a, v))
H_TOP(h_sbc, h_sub(z, a, v))

static inline void h_cmp(h6280 *z, uint8_t r, uint8_t v) {
    z->p &= (uint8_t)~HF_C;
    if (r >= v) z->p |= HF_C;
    hnz(z, (uint8_t)(r - v));
}
static inline void h_bit(h6280 *z, uint8_t v, uint8_t m) {
    z->p = (uint8_t)((z->p & ~(HF_N | HF_V | HF_T | HF_Z)) | (v & 0xC0) | ((v & m) ? 0 : HF_Z));
}
static inline uint8_t h_asl(h6280 *z, uint8_t v) { z->p = (uint8_t)((z->p & ~HF_C) | (v >> 7)); return hnz(z, (uint8_t)(v << 1)); }
static inline uint8_t h_lsr(h6280 *z, uint8_t v) { z->p = (uint8_t)((z->p & ~HF_C) | (v & 1)); return hnz(z, (uint8_t)(v >> 1)); }
static inline uint8_t h_rol(h6280 *z, uint8_t v) {
    int c = z->p & HF_C;
    z->p = (uint8_t)((z->p & ~HF_C) | (v >> 7));
    return hnz(z, (uint8_t)(v << 1 | c));
}
static inline uint8_t h_ror(h6280 *z, uint8_t v) {
    int c = z->p & HF_C;
    z->p = (uint8_t)((z->p & ~HF_C) | (v & 1));
    return hnz(z, (uint8_t)(v >> 1 | c << 7));
}
static inline uint8_t h_tsb(h6280 *z, uint8_t v) {
    z->p = (uint8_t)((z->p & ~(HF_N | HF_V | HF_T | HF_Z)) | (v & 0xC0) | ((v | z->a) ? 0 : HF_Z));
    return (uint8_t)(v | z->a);
}
static inline uint8_t h_trb(h6280 *z, uint8_t v) {
    z->p = (uint8_t)((z->p & ~(HF_N | HF_V | HF_T | HF_Z)) | (v & 0xC0) | ((v & ~z->a) ? 0 : HF_Z));
    return (uint8_t)(v & ~z->a);
}

// --- block transfers: TII TDD TIN TIA TAI -------------------------------------
// kind: 0 TII, 1 TDD, 2 TIN, 3 TIA, 4 TAI

static inline void h_block(h6280 *z, int kind, uint16_t from, uint16_t to, uint16_t len16) {
    long len = len16 ? len16 : 0x10000;
    HCYC(z, 6 * len + 17);
    int alt = 0;
    while (len--) {
        switch (kind) {
        case 0: hwr(z, to++, hrd(z, from++)); break;
        case 1: hwr(z, to--, hrd(z, from--)); break;
        case 2: hwr(z, to, hrd(z, from++)); break;
        case 3: hwr(z, (uint16_t)(to + alt), hrd(z, from++)); alt ^= 1; break;
        default: hwr(z, to++, hrd(z, (uint16_t)(from + alt))); alt ^= 1; break;
        }
    }
}

// --- interrupts ---------------------------------------------------------------

static inline int h6280_irq_ready(const h6280 *z) {
    return !(z->p & HF_I) && (z->irq_lines & ~z->irq_mask & 7);
}

static inline void h6280_take_irq(h6280 *z) {
    uint8_t lines = (uint8_t)(z->irq_lines & ~z->irq_mask);
    uint16_t vec = (lines & H_TIMER) ? 0xFFFA : (lines & H_IRQ1) ? 0xFFF8 : 0xFFF6;
    HCYC(z, 7);
    hpush(z, (uint8_t)(z->pc >> 8));
    hpush(z, (uint8_t)z->pc);
    hpush(z, (uint8_t)(z->p & ~HF_B));
    z->p = (uint8_t)((z->p & ~(HF_D | HF_T)) | HF_I);
    z->pc = hrd16(z, vec);
}
#endif
