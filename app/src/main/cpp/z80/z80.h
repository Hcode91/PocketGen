// PocketGen Z80 interpreter interface.
#ifndef PG_Z80_H
#define PG_Z80_H
#include "z80rt.h"

void z80_init(z80* const z);
void z80_step(z80* const z);
void z80_gen_nmi(z80* const z);
void z80_gen_int(z80* const z, uint8_t data);
void z80_take_interrupts(z80* const z);
#endif
