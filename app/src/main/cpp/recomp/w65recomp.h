// PocketGen 65C816 static recompiler. Code is keyed by its register widths
// and 24-bit address: key = mx << 24 | bank << 16 | address, mx = (P >> 4) & 3.
// The widths are followed through REP and SEP; PLP, RTI and XCE go back to
// the dispatcher, which picks the form matching the live flags. Emulation
// mode, RAM code and entries never reached are interpreted, and entry points
// learned while playing are added on the next start.
#ifndef PG_W65RECOMP_H
#define PG_W65RECOMP_H

#include <stdint.h>

#include "z80recomp.h"  // pg_recomp_result

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    // Byte at a 24-bit address, or -1 where code must not be translated (RAM, I/O, open bus).
    int (*fetch)(void *user, uint32_t addr);
    void *user;
    const uint32_t *entries;  // mx << 24 | bank << 16 | address
    int entry_count;
    int check_every_instruction;
} pg_w65_config;

int pg_w65_recompile(const pg_w65_config *cfg, pg_recomp_result *out);

extern const char pg_w65_prelude[];

#ifdef __cplusplus
}
#endif
#endif
