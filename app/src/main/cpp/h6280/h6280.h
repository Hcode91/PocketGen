// HuC6280 CPU for PocketGen. See h6280rt.h for the state and helpers.
#ifndef PG_H6280_H
#define PG_H6280_H
#include "h6280rt.h"

// Executes one instruction. Interrupts are taken by h6280_step.
void h6280_exec(h6280 *z);

static inline void h6280_reset(h6280 *z) {
    for (int i = 0; i < 8; i++) z->mpr[i] = 0;
    z->p = HF_I | HF_B;
    z->s = 0xFF;
    z->a = z->x = z->y = 0;
    z->speed = 4;
    z->irq_mask = 0;
    z->pc = hrd16(z, 0xFFFE);
}

static inline void h6280_step(h6280 *z) {
    if (h6280_irq_ready(z)) h6280_take_irq(z);
    h6280_exec(z);
}
#endif
