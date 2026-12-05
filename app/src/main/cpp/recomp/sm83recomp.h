// PocketGen SM83 (Game Boy) static recompiler. Code is keyed by the ROM bank it
// runs from and its address: key = bank << 16 | address, bank 0 for $0000-$3FFF.
// Code in the switchable window is walked within its bank; jumps into the
// window from elsewhere go back through the dispatcher, and entry points
// learned while playing are added on the next start. RAM code is interpreted.
#ifndef PG_SM83RECOMP_H
#define PG_SM83RECOMP_H

#include <stdint.h>

#include "z80recomp.h"  // pg_recomp_result

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    // Byte of ROM bank `bank` at a CPU address ($0000-$7FFF), or -1 where code must not be translated.
    int (*fetch)(void *user, int bank, uint16_t addr);
    void *user;
    const uint32_t *entries;  // bank << 16 | address
    int entry_count;
    int check_every_instruction;
} pg_sm83_config;

int pg_sm83_recompile(const pg_sm83_config *cfg, pg_recomp_result *out);

extern const char pg_sm83_prelude[];

#ifdef __cplusplus
}
#endif
#endif
