// PocketGen 6502 interpreter interface.
#ifndef PG_M6502_H
#define PG_M6502_H
#include "m6502rt.h"

void m6502_init(m6502* const z);       // reads the reset vector
void m6502_exec(m6502* const z, uint8_t opcode);
void m6502_step(m6502* const z);       // one instruction, or one interrupt entry
void m6502_take_interrupts(m6502* const z);
#endif
