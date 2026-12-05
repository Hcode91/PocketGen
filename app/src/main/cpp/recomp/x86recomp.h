// PocketGen 8086 static recompiler: walks real-mode code from entry points and
// emits C in which each instruction is the interpreter's own body (from
// tools/gen_x86.py) with its operands, addresses and branch targets baked in.
// Keys are CS << 16 | IP.
#ifndef PG_X86RECOMP_H
#define PG_X86RECOMP_H

#include <stdint.h>

#include "z80recomp.h"  // pg_recomp_result

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    // Code byte at a linear address, or -1 where code must not be translated.
    int (*fetch)(void *user, uint32_t linear);
    void *user;
    const uint32_t *entries;  // CS << 16 | IP
    int entry_count;
    int check_every_instruction;
    int model;                // 0: 8088, 1: 80286 real mode (x86.model)
    int guard;                // stop before each instruction once z->code_dirty is set
} pg_x86_config;

int pg_x86_recompile(const pg_x86_config *cfg, pg_recomp_result *out);

extern const char pg_x86_prelude[];

#ifdef __cplusplus
}
#endif
#endif
