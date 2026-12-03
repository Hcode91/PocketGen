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

typedef struct {
    // ROM byte at addr with window bank `bank` selected, or -1 if not ROM.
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
} pg_m6502_config;

int pg_m6502_recompile(const pg_m6502_config *cfg, pg_recomp_result *out);

extern const char pg_m6502_prelude[];

#ifdef __cplusplus
}
#endif
#endif
