// See z80native.h.
#include "z80native.h"

#include "z80recomp.h"

int pg_z80_native_build(pg_z80_native *n, const char *generated, const pg_z80_hooks *hooks) {
    pg_native_hooks h = {(void *)hooks->fallback, (void *)hooks->bank, (void *)hooks->take_interrupts};
    return pg_native_build(n, pg_z80rt_text, pg_z80_prelude, generated, &h);
}
