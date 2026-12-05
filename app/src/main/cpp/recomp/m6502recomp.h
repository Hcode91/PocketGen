// PocketGen 6502 static recompiler. Same scheme as the Z80 one (z80recomp.h):
// walk the code from the vectors, emit one constant-folded translation per
// reachable instruction, compile on the device, fall back to the interpreter
// for anything not seen ahead of time.
#ifndef PG_M6502RECOMP_H
#define PG_M6502RECOMP_H

#include <stddef.h>
#include <stdint.h>

#include "z80recomp.h"  // pg_window, PG_KEY, pg_recomp_result

#ifdef __cplusplus
extern "C" {
#endif

#define PG_VOLATILE 0x100

typedef struct {
    // ROM byte at addr with window bank `bank` selected, or -1 if not ROM.
    // PG_VOLATILE | byte marks an operand byte the program rewrites: the
    // translation reads it from memory when it runs instead of baking it in.
    int (*fetch)(void *user, int bank, uint16_t addr);
    void *user;
    const pg_window *window;  // NULL: no banked window
    const uint32_t *entries;  // keys as in z80recomp.h
    int entry_count;
    int check_every_instruction;
    // Stores that may reach this address or above can switch the window's
    // bank (e.g. 0x8000 for most NES mappers). Translated code inside the
    // window re-checks its bank after such stores. 0: never.
    uint32_t bank_write_threshold;
    // Window split into independently banked slots of this many bytes (e.g.
    // 0x2000 for MMC3). A key's bank is the one in the slot holding the
    // instruction; the board's pg_bank answers for the slot holding z->pc.
    // 0: one slot.
    uint32_t slot_size;
    // Don't guess the bank of a jump into the window from outside it (normally
    // every bank is tried): such targets go to the dispatcher, and the entries
    // learned while playing fill them in. For big banked games whose guesses
    // would mostly be data.
    int no_bank_guess;
    // Check for interrupts before every instruction, as the interpreter does
    // (for boards that raise them mid-instruction-stream: scanline IRQs, a
    // CLI letting one in, an NMI enabled during vblank).
    int irq_every_instruction;
} pg_m6502_config;

int pg_m6502_recompile(const pg_m6502_config *cfg, pg_recomp_result *out);

extern const char pg_m6502_prelude[];

#ifdef __cplusplus
}
#endif
#endif
