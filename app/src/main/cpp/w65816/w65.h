// WDC 65C816 CPU for PocketGen. See w65rt.h for the state and helpers.
#ifndef PG_W65_H
#define PG_W65_H
#include "w65rt.h"

#ifdef __cplusplus
extern "C" {
#endif

// Instruction lengths, by mx * 256 + opcode.
extern const unsigned char pg_w65_len[1024];

// Executes one instruction. Interrupts are taken by w65_step.
void w65_exec(w65 *z);

// Power-on: emulation mode, PC from the reset vector.
static inline void w65_reset(w65 *z) {
    z->e = 1;
    z->p = W_M | W_X | W_I;
    z->d = 0;
    z->dbr = z->pbr = 0;
    z->s = 0x1FF;
    z->x &= 0xFF;
    z->y &= 0xFF;
    z->waiting = z->stopped = 0;
    z->nmi = 0;
    uint16_t pc = wrd(z, 0xFFFC);
    pc |= (uint16_t)(wrd(z, 0xFFFD) << 8);
    z->pc = pc;
}

static inline void w65_step(w65 *z) {
    if (w65_irq_ready(z)) { w65_take_irq(z); return; }
    w65_exec(z);
}

#ifdef __cplusplus
}
#endif
#endif
