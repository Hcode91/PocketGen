// Turns recompiled Z80 C source into callable native code with libtcc.
#ifndef PG_Z80NATIVE_H
#define PG_Z80NATIVE_H

#include "../z80/z80.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*pg_run_fn)(z80 *z, unsigned long until);

typedef struct {
    void *tcc;      // TCCState*
    pg_run_fn run;  // NULL until built
    char error[1024];
} pg_z80_native;

// Board callbacks the generated code calls by name.
typedef struct {
    void (*fallback)(z80 *z);
    int (*bank)(z80 *z);
    void (*take_interrupts)(z80 *z);
} pg_z80_hooks;

// The text of z80rt.h, embedded at build time.
extern const char pg_z80rt_text[];

// Compiles `generated` (from pg_z80_recompile). Returns 0 on success; on
// failure `n->error` says why and n->run stays NULL.
int pg_z80_native_build(pg_z80_native *n, const char *generated, const pg_z80_hooks *hooks);
void pg_z80_native_free(pg_z80_native *n);

#ifdef __cplusplus
}
#endif
#endif
