// 8086 CPU for PocketGen. See x86rt.h for the state and helpers.
#ifndef PG_X86_H
#define PG_X86_H
#include "x86rt.h"

// Executes one instruction (with its prefixes). Interrupts are the caller's
// business: see x86_take_interrupts.
void x86_exec88(x86 *z);
void x86_exec286(x86 *z);
static inline void x86_exec(x86 *z) {
    if (z->model) x86_exec286(z); else x86_exec88(z);
}

// Takes a pending hardware interrupt if IF allows it.
static inline void x86_take_interrupts(x86 *z) {
    if (z->intr && (z->flags & F_IF)) {
        int v = z->irq_ack(z);
        if (v >= 0) { z->halted = 0; x86_interrupt(z, v); }
    }
}
#endif
