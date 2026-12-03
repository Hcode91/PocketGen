// See z80native.h.
#include "z80native.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libtcc.h"
#include "z80recomp.h"

static void on_error(void *opaque, const char *msg) {
    pg_z80_native *n = (pg_z80_native *)opaque;
    size_t used = strlen(n->error);
    if (used + 2 < sizeof n->error) {
        snprintf(n->error + used, sizeof n->error - used, "%s%s", used ? "\n" : "", msg);
    }
}

// Generated code needs no C library, but TinyCC may emit calls to these for
// large copies.
static void *pg_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
static void *pg_memset(void *d, int c, size_t n) { return memset(d, c, n); }
static void *pg_memmove(void *d, const void *s, size_t n) { return memmove(d, s, n); }

int pg_z80_native_build(pg_z80_native *n, const char *generated, const pg_z80_hooks *hooks) {
    memset(n, 0, sizeof *n);
    size_t len = strlen(pg_z80rt_text) + strlen(pg_z80_prelude) + strlen(generated) + 64;
    char *src = (char *)malloc(len);
    if (!src) { snprintf(n->error, sizeof n->error, "out of memory"); return -1; }
    snprintf(src, len, "#define PG_TCC 1\n%s\n%s\n%s", pg_z80rt_text, pg_z80_prelude, generated);

    TCCState *s = tcc_new();
    if (!s) { free(src); snprintf(n->error, sizeof n->error, "tcc_new failed"); return -1; }
    tcc_set_error_func(s, n, on_error);
    tcc_set_options(s, "-nostdinc -nostdlib -w");
    tcc_set_output_type(s, TCC_OUTPUT_MEMORY);
    int rc = tcc_compile_string(s, src);
    free(src);
    if (rc < 0) { tcc_delete(s); return -1; }

    tcc_add_symbol(s, "pg_fallback", (const void *)hooks->fallback);
    tcc_add_symbol(s, "pg_bank", (const void *)hooks->bank);
    tcc_add_symbol(s, "pg_take_interrupts", (const void *)hooks->take_interrupts);
    tcc_add_symbol(s, "memcpy", (const void *)pg_memcpy);
    tcc_add_symbol(s, "memset", (const void *)pg_memset);
    tcc_add_symbol(s, "memmove", (const void *)pg_memmove);
    if (tcc_relocate(s) < 0) { tcc_delete(s); return -1; }

    n->run = (pg_run_fn)tcc_get_symbol(s, "pg_run");
    if (!n->run) {
        tcc_delete(s);
        snprintf(n->error, sizeof n->error, "pg_run not found in generated code");
        return -1;
    }
    n->tcc = s;
    return 0;
}

void pg_z80_native_free(pg_z80_native *n) {
    if (n->tcc) tcc_delete((TCCState *)n->tcc);
    n->tcc = NULL;
    n->run = NULL;
}
