// Differential test for the PocketGen 6502 recompiler: random ROMs are
// recompiled, compiled with TinyCC and run from random states; registers,
// RAM, I/O writes and cycle counts must match the interpreter exactly (the
// interpreter itself is checked against SingleStepTests in tests/m6502sst).
//
// Memory: 0000-07FF RAM (mirrored to 1FFF), 2000-7FFF I/O,
// 8000-BFFF ROM window with 2 banks (any write at 8000+ selects bank v&1),
// C000-FFFF fixed ROM.
// Usage: difftest <roms> <states-per-rom> [seed]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../app/src/main/cpp/m6502/m6502.h"
#include "../../app/src/main/cpp/recomp/m6502recomp.h"
#include "../../app/src/main/cpp/recomp/native.h"

static uint64_t rng = 88172645463325252ull;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 16); }

typedef struct {
    uint8_t rom[0xC000];  // 0000-3FFF bank 0, 4000-7FFF fixed, 8000-BFFF bank 1
    uint8_t ram[0x800];
    int bank;
    uint64_t io_hash;
} env;

static int rom_index(int bank, uint16_t a) {
    if (a >= 0xC000) return 0x4000 + (a - 0xC000);
    return (bank ? 0x8000 : 0) + (a - 0x8000);
}

static uint8_t rd(void *u, uint16_t a) {
    env *e = (env *)u;
    if (a < 0x2000) return e->ram[a & 0x7FF];
    if (a < 0x8000) return (uint8_t)((a * 7) ^ (a >> 8));
    return e->rom[rom_index(e->bank, a)];
}
static void wr(void *u, uint16_t a, uint8_t v) {
    env *e = (env *)u;
    if (a < 0x2000) e->ram[a & 0x7FF] = v;
    else if (a < 0x8000) e->io_hash = e->io_hash * 1099511628211ull ^ ((uint64_t)a << 8 | v);
    else e->bank = v & 1;
}

static long fallbacks;
static void fb(m6502 *z) { if (!z->jammed) fallbacks++; m6502_step(z); }
static int bank(m6502 *z) { return ((env *)z->userdata)->bank; }
static void irq(m6502 *z) { m6502_take_interrupts(z); }
static int fetch(void *u, int b, uint16_t a) { return a >= 0x8000 ? ((env *)u)->rom[rom_index(b, a)] : -1; }

typedef void (*run_fn)(m6502 *, unsigned long);

int main(int argc, char **argv) {
    int roms = argc > 1 ? atoi(argv[1]) : 10, states = argc > 2 ? atoi(argv[2]) : 200;
    if (argc > 3) rng ^= strtoull(argv[3], NULL, 10) * 2654435761ull;
    static env base, e1, e2;
    long cases = 0, failures = 0, insns = 0;
    for (int r = 0; r < roms; r++) {
        for (unsigned i = 0; i < sizeof base.rom; i++) base.rom[i] = (uint8_t)rnd();
        uint32_t entries[260];
        int ne = 0;
        // a few "lda #n; sta $8000" bank switches in every region
        for (int k = 0; k < 96; k++) {
            int at = (int)(rnd() % (sizeof base.rom - 5));
            base.rom[at] = 0xA9; base.rom[at + 1] = (uint8_t)rnd(); base.rom[at + 2] = 0x8D;
            base.rom[at + 3] = 0x00; base.rom[at + 4] = (uint8_t)(0x80 + (rnd() & 0x7F));
        }
        entries[ne++] = (uint32_t)(base.rom[0x7FFC] | base.rom[0x7FFD] << 8);
        entries[ne++] = (uint32_t)(base.rom[0x7FFA] | base.rom[0x7FFB] << 8);
        entries[ne++] = (uint32_t)(base.rom[0x7FFE] | base.rom[0x7FFF] << 8);
        while (ne < 260) entries[ne++] = 0x8000 | (rnd() & 0x7FFF);
        for (int mode = 0; mode < 2; mode++) {
            pg_m6502_config cfg = {0};
            cfg.fetch = fetch; cfg.user = &base; cfg.entries = entries; cfg.entry_count = ne;
            cfg.check_every_instruction = mode == 0;
            pg_window win = {0x8000, 0xBFFF, 2};
            cfg.window = &win;
            cfg.bank_write_threshold = 0x8000;
            pg_recomp_result res;
            if (pg_m6502_recompile(&cfg, &res)) { printf("recompile failed\n"); return 1; }
            insns += res.instructions;
            pg_native n;
            pg_native_hooks h = {(void *)fb, (void *)bank, (void *)irq};
            if (pg_native_build(&n, pg_m6502rt_text, pg_m6502_prelude, res.source, &h)) {
                printf("build failed: %s\n", n.error); return 1;
            }
            run_fn run = (run_fn)n.run;
            for (int t = 0; t < states; t++) {
                e1 = base;
                if (t & 1) for (unsigned i = 0; i < sizeof e1.ram; i++) e1.ram[i] = (uint8_t)rnd();
                else for (unsigned i = 0; i + 2 < sizeof e1.ram; i += 3) {
                    uint32_t tg = entries[rnd() % (unsigned)ne];
                    e1.ram[i] = 0x4C; e1.ram[i + 1] = (uint8_t)tg; e1.ram[i + 2] = (uint8_t)(tg >> 8);
                }
                e1.io_hash = 0;
                e1.bank = (int)(rnd() & 1);
                e2 = e1;
                m6502 a = {0}, b;
                a.read_byte = rd; a.write_byte = wr;
                a.pc = (rnd() & 3) ? (uint16_t)entries[rnd() % (unsigned)ne] : (uint16_t)rnd();
                a.a = (uint8_t)rnd(); a.x = (uint8_t)rnd(); a.y = (uint8_t)rnd(); a.s = (uint8_t)rnd();
                a.p = (uint8_t)(rnd() | FU); a.cyc = rnd() & 0xFFFF;
                if ((rnd() & 7) == 0) a.nmi_pending = 1;
                b = a;
                a.userdata = &e1; b.userdata = &e2;
                unsigned long until = a.cyc + 1000 + rnd() % 30000;
                run(&b, until);
                unsigned long stop = mode == 0 ? until : b.cyc;
                while (a.cyc < stop) m6502_step(&a);
                cases++;
                int bad = a.pc != b.pc || a.a != b.a || a.x != b.x || a.y != b.y || a.s != b.s || a.p != b.p ||
                          a.cyc != b.cyc || a.jammed != b.jammed || a.nmi_pending != b.nmi_pending ||
                          memcmp(e1.ram, e2.ram, sizeof e1.ram) || e1.io_hash != e2.io_hash || e1.bank != e2.bank;
                if (bad) {
                    failures++;
                    printf("MISMATCH rom %d mode %d case %d: pc %04X/%04X a %02X/%02X x %02X/%02X y %02X/%02X s %02X/%02X p %02X/%02X cyc %lu/%lu ram %d io %d\n",
                           r, mode, t, a.pc, b.pc, a.a, b.a, a.x, b.x, a.y, b.y, a.s, b.s, a.p, b.p, a.cyc, b.cyc,
                           memcmp(e1.ram, e2.ram, sizeof e1.ram) != 0, e1.io_hash != e2.io_hash);
                    if (failures > 10) return 1;
                }
            }
            pg_native_free(&n);
            free(res.source);
        }
    }
    printf("%ld cases, %ld failures, %ld instructions translated, %ld interpreter steps\n", cases, failures, insns, fallbacks);
    return failures ? 1 : 0;
}
