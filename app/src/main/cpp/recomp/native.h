// Turns recompiled C source into callable native code with libtcc.
// CPU-agnostic: the caller supplies the runtime header text and prelude.
#ifndef PG_NATIVE_H
#define PG_NATIVE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *tcc;      // TCCState*
    void *run;      // pg_run, NULL until built; cast to the CPU's run type
    char error[1024];
} pg_native;

typedef struct {
    void *fallback;         // void pg_fallback(CPU*)
    void *bank;             // int pg_bank(CPU*)
    void *take_interrupts;  // void pg_take_interrupts(CPU*)
} pg_native_hooks;

// Compiles runtime_header + prelude + generated. Returns 0 on success; on
// failure n->error says why and n->run stays NULL.
int pg_native_build(pg_native *n, const char *runtime_header, const char *prelude, const char *generated,
                    const pg_native_hooks *hooks);
void pg_native_free(pg_native *n);

// Runtime header texts, embedded at build time.
extern const char pg_z80rt_text[];
extern const char pg_m6502rt_text[];
extern const char pg_x86rt_text[];

#ifdef __cplusplus
}
#endif
#endif
