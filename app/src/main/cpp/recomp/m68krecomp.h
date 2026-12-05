// PocketGen 68000 static recompiler: walks code from entry points and emits C
// in which each instruction is the interpreter's own body (from
// tools/gen_m68k.py) with its registers, extension words and branch targets
// baked in. Keys are 24-bit addresses.
#ifndef PG_M68KRECOMP_H
#define PG_M68KRECOMP_H

#include <stdint.h>

#include "z80recomp.h"  // pg_recomp_result

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    // Code word at an even address, or -1 where code must not be translated.
    int (*fetch16)(void *user, uint32_t addr);
    void *user;
    const uint32_t *entries;
    int entry_count;
    int check_every_instruction;
    // Code in RAM: each instruction first checks z->dirtymap for its bytes
    // and hands a changed one to pg_fallback (the interpreter).
    int guard;
} pg_m68k_config;

int pg_m68k_recompile(const pg_m68k_config *cfg, pg_recomp_result *out);

extern const char pg_m68k_prelude[];

#ifdef __cplusplus
}
#endif
#endif
