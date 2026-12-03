// 68000 CPU for PocketGen. See m68krt.h for the state and helpers.
#ifndef PG_M68K_H
#define PG_M68K_H
#include "m68krt.h"

// Executes one instruction. Interrupts are the caller's business.
void m68k_exec(m68k *z);
// opcode -> handler + 1 (0: illegal), shared with the recompiler
const uint16_t *m68k_opmap(void);

static inline void m68k_reset(m68k *z) {
    z->sr = 0x2700;
    z->ssp = 0;
    z->a[7] = rd32(z, 0);
    z->pc = rd32(z, 4);
    z->stopped = 0;
}

// Takes the board's interrupt (autovectored) if its level beats the mask.
static inline void m68k_take_interrupts(m68k *z) {
    int lvl = z->irq_level;
    if (lvl > 0 && (lvl == 7 || lvl > ((z->sr >> 8) & 7))) {
        if (lvl == 7) { if (z->nmi_edge) return; z->nmi_edge = 1; }
        uint16_t old = z->sr;
        m68k_exception(z, 24 + lvl, z->pc);
        (void)old;
        z->sr = (uint16_t)((z->sr & ~0x0700) | (lvl << 8));
        z->cyc += 10;
    } else if (lvl < 7) {
        z->nmi_edge = 0;
    }
}

static inline void m68k_step(m68k *z) {
    m68k_take_interrupts(z);
    if (z->stopped) { z->cyc += 4; return; }
    m68k_exec(z);
}
#endif
