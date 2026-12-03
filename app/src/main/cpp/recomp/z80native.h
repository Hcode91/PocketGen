// Z80 convenience wrapper around native.h.
#ifndef PG_Z80NATIVE_H
#define PG_Z80NATIVE_H

#include "../z80/z80.h"
#include "native.h"

typedef void (*pg_run_fn)(z80 *z, unsigned long until);

typedef struct {
    void (*fallback)(z80 *z);
    int (*bank)(z80 *z);
    void (*take_interrupts)(z80 *z);
} pg_z80_hooks;

typedef pg_native pg_z80_native;

int pg_z80_native_build(pg_z80_native *n, const char *generated, const pg_z80_hooks *hooks);
#define pg_z80_native_free pg_native_free
#endif
