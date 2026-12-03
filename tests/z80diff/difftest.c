// Differential test for the PocketGen Z80 recompiler.
//
// For many random ROMs: recompile the ROM, compile the generated C with
// TinyCC (as the app does on the phone), then run it from many random CPU
// states and compare registers, RAM, port writes and cycle counts against the
// unmodified reference interpreter.
//
// Usage: difftest <z80rt.h path> <roms> <states-per-rom> [seed]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "env.h"
#include "libtcc.h"
#include "../../app/src/main/cpp/recomp/z80recomp.h"
#include "../../app/src/main/cpp/z80/z80.h"

static uint64_t rng = 88172645463325252ull;
static uint32_t rnd(void) {
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return (uint32_t)(rng >> 16);
}

// ---- recompiled side ---------------------------------------------------
static uint8_t r_in(z80 *z, uint8_t port) { return env_in((env *)z->userdata, port); }
static void r_out(z80 *z, uint8_t port, uint8_t v) { env_out((env *)z->userdata, port, v); }
long fallbacks;
void pg_fallback(z80 *z) { if (!z->halted) fallbacks++; z80_step(z); }
int pg_bank(z80 *z) { return ((env *)z->userdata)->bank; }
void pg_take_interrupts(z80 *z) { z80_take_interrupts(z); }

static int fetch(void *user, int bank, uint16_t a) {
    env *e = (env *)user;
    if (a >= 0x8000) return -1;
    if (a >= 0x4000 && a < 0x6000 && bank == 1) return e->rom[0x8000 + (a - 0x4000)];
    return e->rom[a];
}


typedef void (*run_fn)(z80 *, unsigned long);

static void recomp_run(run_fn run, ts_state *s, env *e, unsigned long until) {
    z80 z;
    z80_init(&z);
    z.read_byte = env_read; z.write_byte = env_write; z.port_in = r_in; z.port_out = r_out; z.userdata = e;
    z.pc = s->pc; z.sp = s->sp; z.ix = s->ix; z.iy = s->iy; z.mem_ptr = s->wz;
    z.a = s->a; set_f(&z, s->f); z.b = s->b; z.c = s->c; z.d = s->d; z.e = s->e; z.h = s->h; z.l = s->l;
    z.a_ = s->a_; z.f_ = s->f_; z.b_ = s->b_; z.c_ = s->c_; z.d_ = s->d_; z.e_ = s->e_; z.h_ = s->h_; z.l_ = s->l_;
    z.i = s->i; z.r = s->r; z.iff1 = s->iff1; z.iff2 = s->iff2; z.interrupt_mode = s->im;
    z.halted = s->halted; z.iff_delay = s->iff_delay; z.cyc = s->cyc;
    run(&z, until);
    s->pc = z.pc; s->sp = z.sp; s->ix = z.ix; s->iy = z.iy; s->wz = z.mem_ptr;
    s->a = z.a; s->f = get_f(&z); s->b = z.b; s->c = z.c; s->d = z.d; s->e = z.e; s->h = z.h; s->l = z.l;
    s->a_ = z.a_; s->f_ = z.f_; s->b_ = z.b_; s->c_ = z.c_; s->d_ = z.d_; s->e_ = z.e_; s->h_ = z.h_; s->l_ = z.l_;
    s->i = z.i; s->r = z.r; s->iff1 = z.iff1; s->iff2 = z.iff2; s->im = z.interrupt_mode;
    s->halted = z.halted; s->iff_delay = z.iff_delay; s->cyc = z.cyc;
}

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) exit(2);
    b[n] = 0;
    fclose(f);
    return b;
}

static void tcc_err(void *opaque, const char *msg) { (void)opaque; fprintf(stderr, "tcc: %s\n", msg); }

static TCCState *compile(const char *rt, const char *gen, run_fn *out) {
    size_t n = strlen(rt) + strlen(pg_z80_prelude) + strlen(gen) + 64;
    char *src = malloc(n);
    snprintf(src, n, "#define PG_TCC 1\n%s\n%s\n%s", rt, pg_z80_prelude, gen);
    TCCState *s = tcc_new();
    tcc_set_error_func(s, NULL, tcc_err);
    tcc_set_lib_path(s, TCC_LIB_DIR);
    tcc_set_options(s, "-nostdinc -nostdlib -w");
    tcc_set_output_type(s, TCC_OUTPUT_MEMORY);
    if (tcc_compile_string(s, src) < 0) { fprintf(stderr, "compile failed\n"); exit(3); }
    tcc_add_symbol(s, "pg_fallback", (void *)pg_fallback);
    tcc_add_symbol(s, "pg_bank", (void *)pg_bank);
    tcc_add_symbol(s, "pg_take_interrupts", (void *)pg_take_interrupts);
    if (tcc_relocate(s) < 0) { fprintf(stderr, "relocate failed\n"); exit(3); }
    *out = (run_fn)tcc_get_symbol(s, "pg_run");
    free(src);
    return s;
}

static void random_rom(env *e) {
    for (int i = 0; i < (int)sizeof e->rom; i++) {
        uint8_t b = (uint8_t)rnd();
        // Fewer HALTs, more realistic flow: halts mostly turn into NOPs.
        if (b == 0x76 && (rnd() & 63)) b = 0x00;
        e->rom[i] = b;
    }
    // Sprinkle some bank-switch sequences: ld a,n ; out (0xFE),a
    for (int k = 0; k < 64; k++) {
        int at = (int)(rnd() % (0x8000 - 4));
        e->rom[at] = 0x3E; e->rom[at + 1] = (uint8_t)rnd(); e->rom[at + 2] = 0xD3; e->rom[at + 3] = 0xFE;
    }
}

static void random_state(ts_state *s, uint16_t pc) {
    memset(s, 0, sizeof *s);
    s->pc = pc; s->sp = (uint16_t)(0xC000 + (rnd() & 0x3FFF)); s->ix = (uint16_t)rnd(); s->iy = (uint16_t)rnd();
    s->wz = (uint16_t)rnd();
    uint8_t *r8[] = {&s->a, &s->f, &s->b, &s->c, &s->d, &s->e, &s->h, &s->l,
                     &s->a_, &s->f_, &s->b_, &s->c_, &s->d_, &s->e_, &s->h_, &s->l_, &s->i, &s->r};
    for (unsigned i = 0; i < sizeof r8 / sizeof *r8; i++) *r8[i] = (uint8_t)rnd();
    s->iff1 = s->iff2 = (uint8_t)(rnd() & 1);
    s->im = (uint8_t)(rnd() % 3);
    s->cyc = rnd() & 0xFFFF;
}

static int compare(const ts_state *a, const env *ea, const ts_state *b, const env *eb) {
    int bad = 0;
#define CK(f) if (a->f != b->f) { printf("  %-6s ref=%lX got=%lX\n", #f, (unsigned long)a->f, (unsigned long)b->f); bad = 1; }
    CK(pc) CK(sp) CK(ix) CK(iy) CK(wz) CK(a) CK(f) CK(b) CK(c) CK(d) CK(e) CK(h) CK(l)
    CK(a_) CK(f_) CK(b_) CK(c_) CK(d_) CK(e_) CK(h_) CK(l_) CK(i) CK(r) CK(iff1) CK(iff2)
    CK(im) CK(halted) CK(iff_delay) CK(cyc)
#undef CK
    if (memcmp(ea->ram, eb->ram, sizeof ea->ram)) { printf("  RAM differs\n"); bad = 1; }
    if (ea->port_hash != eb->port_hash) { printf("  port writes differ\n"); bad = 1; }
    if (ea->bank != eb->bank) { printf("  bank differs\n"); bad = 1; }
    return bad;
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s z80rt.h roms states [seed]\n", argv[0]); return 2; }
    char *rt = read_file(argv[1]);
    int roms = atoi(argv[2]), states = atoi(argv[3]);
    if (argc > 4) rng ^= (uint64_t)strtoull(argv[4], NULL, 10) * 2654435761ull;

    static env base, e1, e2;
    pg_window win = {0x4000, 0x5FFF, 2};
    long cases = 0, failures = 0, insns = 0;

    for (int rom = 0; rom < roms; rom++) {
        memset(&base, 0, sizeof base);
        random_rom(&base);
        uint32_t entries[259];
        int ne = 0;
        entries[ne++] = 0x0000; entries[ne++] = 0x0038; entries[ne++] = 0x0066;
        while (ne < 259) entries[ne++] = rnd() & 0x7FFF;

        for (int mode = 0; mode < 2; mode++) {
            pg_recomp_config cfg = {0};
            cfg.fetch = fetch; cfg.user = &base; cfg.window = &win;
            cfg.entries = entries; cfg.entry_count = ne;
            cfg.check_every_instruction = mode == 0;
            cfg.dispatch_after_out = 1;
            pg_recomp_result res;
            if (pg_z80_recompile(&cfg, &res)) { printf("recompile failed\n"); return 1; }
            insns += res.instructions;
            run_fn run;
            TCCState *ts = compile(rt, res.source, &run);

            for (int t = 0; t < states; t++) {
                ts_state s0, s1, s2;
                uint16_t pc = (rnd() & 3) ? (uint16_t)entries[rnd() % (unsigned)ne] : (uint16_t)rnd();
                random_state(&s0, pc);
                e1 = base;
                if (t & 1) {
                    for (unsigned i = 0; i < sizeof e1.ram; i++) e1.ram[i] = (uint8_t)rnd();
                } else {
                    // RAM full of "jp <entry>" so stray jumps land back in ROM
                    // and most time is spent in translated code.
                    for (unsigned i = 0; i + 2 < sizeof e1.ram; i += 3) {
                        uint16_t tgt = (uint16_t)entries[rnd() % (unsigned)ne];
                        e1.ram[i] = 0xC3; e1.ram[i + 1] = (uint8_t)tgt; e1.ram[i + 2] = (uint8_t)(tgt >> 8);
                    }
                }
                e1.bank = (int)(rnd() & 1);
                e1.port_hash = 0;
                e2 = e1;
                s1 = s0; s2 = s0;
                unsigned long until = s0.cyc + 2000 + (rnd() % 20000);
                recomp_run(run, &s2, &e2, until);
                // Production code stops at the first block boundary past the
                // budget; step the reference to exactly the same cycle.
                oracle_run(&s1, &e1, mode == 0 ? until : s2.cyc);
                cases++;
                if (compare(&s1, &e1, &s2, &e2)) {
                    failures++;
                    printf("MISMATCH rom %d mode %d case %d start pc=%04X\n", rom, mode, t, s0.pc);
                    if (failures > 10) { printf("too many failures\n"); return 1; }
                }
            }
            tcc_delete(ts);
            free(res.source);
        }
    }
    printf("%ld cases, %ld failures, %ld instructions translated, %ld interpreter steps\n", cases, failures, insns, fallbacks);
    return failures ? 1 : 0;
}
