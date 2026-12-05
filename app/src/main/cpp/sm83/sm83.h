// SM83 (Game Boy) CPU for PocketGen. See sm83rt.h for the state and helpers.
#ifndef PG_SM83_H
#define PG_SM83_H
#include "sm83rt.h"

// Executes one instruction. Interrupts are taken by sm83_step.
void sm83_exec(sm83 *z);

// State after the boot ROM has run (DMG).
static inline void sm83_reset(sm83 *z) {
    z->a = 0x01; z->f = 0xB0; z->b = 0x00; z->c = 0x13; z->d = 0x00; z->e = 0xD8; z->h = 0x01; z->l = 0x4D;
    z->sp = 0xFFFE;
    z->pc = 0x0100;
    z->ime = 0;
    z->ei_delay = 0;
    z->halted = 0;
}

static inline void sm83_step(sm83 *z) {
    if (z->halted) {
        if (z->ie & z->iflag & 0x1F) z->halted = 0;
        else { GCYC(z, 4); return; }
    }
    if (sm83_irq_ready(z)) { sm83_take_irq(z); return; }
    int delay = z->ei_delay;
    sm83_exec(z);
    if (delay && z->ei_delay) { z->ei_delay = 0; z->ime = 1; }
}
#endif
