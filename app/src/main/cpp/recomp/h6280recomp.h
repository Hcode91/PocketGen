// PocketGen HuC6280 static recompiler. Code is keyed by the 8 KB page mapped
// where it runs and its logical address: key = page << 16 | address. Code is
// walked within its own 8 KB slot (the mapping of other slots isn't known
// ahead of time); jumps elsewhere go back through the dispatcher, and entry
// points learned while playing are added on the next start.
#ifndef PG_H6280RECOMP_H
#define PG_H6280RECOMP_H

#include <stdint.h>

#include "z80recomp.h"  // pg_recomp_result

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    // Byte of a page (0-255) at an offset in it, or -1 where code must not be translated.
    int (*fetch)(void *user, int page, uint16_t offset);
    void *user;
    const uint32_t *entries;  // page << 16 | logical address
    int entry_count;
    int check_every_instruction;
} pg_h6280_config;

int pg_h6280_recompile(const pg_h6280_config *cfg, pg_recomp_result *out);

extern const char pg_h6280_prelude[];

#ifdef __cplusplus
}
#endif
#endif
