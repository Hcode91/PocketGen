// See native.h.
#include "native.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libtcc.h"

static void on_error(void *opaque, const char *msg) {
    pg_native *n = (pg_native *)opaque;
    size_t used = strlen(n->error);
    if (used + 2 < sizeof n->error)
        snprintf(n->error + used, sizeof n->error - used, "%s%s", used ? "\n" : "", msg);
}

// Generated code needs no C library, but TinyCC may emit calls to these.
static void *pg_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
static void *pg_memset(void *d, int c, size_t n) { return memset(d, c, n); }
static void *pg_memmove(void *d, const void *s, size_t n) { return memmove(d, s, n); }

int pg_native_build(pg_native *n, const char *rt, const char *prelude, const char *generated,
                    const pg_native_hooks *hooks) {
    memset(n, 0, sizeof *n);
    size_t len = strlen(rt) + strlen(prelude) + strlen(generated) + 64;
    char *src = (char *)malloc(len);
    if (!src) { snprintf(n->error, sizeof n->error, "out of memory"); return -1; }
    snprintf(src, len, "#define PG_TCC 1\n%s\n%s\n%s", rt, prelude, generated);

    TCCState *s = tcc_new();
    if (!s) { free(src); snprintf(n->error, sizeof n->error, "tcc_new failed"); return -1; }
    tcc_set_error_func(s, n, on_error);
    tcc_set_options(s, "-nostdinc -nostdlib -w");
    tcc_set_output_type(s, TCC_OUTPUT_MEMORY);
    int rc = tcc_compile_string(s, src);
    free(src);
    if (rc < 0) { tcc_delete(s); return -1; }

    tcc_add_symbol(s, "pg_fallback", hooks->fallback);
    tcc_add_symbol(s, "pg_bank", hooks->bank);
    tcc_add_symbol(s, "pg_take_interrupts", hooks->take_interrupts);
    tcc_add_symbol(s, "memcpy", (const void *)pg_memcpy);
    tcc_add_symbol(s, "memset", (const void *)pg_memset);
    tcc_add_symbol(s, "memmove", (const void *)pg_memmove);
    if (tcc_relocate(s) < 0) { tcc_delete(s); return -1; }

    n->run = tcc_get_symbol(s, "pg_run");
    if (!n->run) {
        tcc_delete(s);
        snprintf(n->error, sizeof n->error, "pg_run not found in generated code");
        return -1;
    }
    n->tcc = s;
    return 0;
}

void pg_native_free(pg_native *n) {
    if (n->tcc) tcc_delete((TCCState *)n->tcc);
    n->tcc = NULL;
    n->run = NULL;
}
