// Host runner for the C64 board: plays a HuCard headless with scripted
// input, checks the recompiled path against the interpreter frame by frame
// (video, audio, RAM), learns missed entry points over passes, writes PPMs.
// Usage: run <disk.d64> <frames> <outdir> [passes]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/board/c64.h"

static uint32_t script(int f) {
    // fire now and then; wander about with the stick
    uint32_t b = 0;
    if (f % 100 >= 80 && f % 100 < 86) b |= C64_FIRE;
    if (f > 900) {
        int ph = (f / 37) % 6;
        if (ph == 0) b |= C64_RIGHT;
        if (ph == 2) b |= C64_DOWN;
        if (ph == 3) b |= C64_LEFT;
        if (ph == 5) b |= C64_UP;
    }
    if (f % 700 >= 650 && f % 700 < 655) b |= C64_SPACE;
    return b;
}

static void save_ppm(const char *path, const uint32_t *px) {
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 %d %d 255\n", C64_W, C64_H);
    for (int i = 0; i < C64_W * C64_H; i++) {
        uint8_t c[3] = {(uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8), (uint8_t)px[i]};
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

static int cmp_u32(const void *x, const void *y) { uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y; return a < b ? -1 : a > b; }

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    static uint8_t img[1 << 20];
    int size = (int)fread(img, 1, sizeof img, f);
    fclose(f);
    int frames = atoi(argv[2]);
    int passes = argc > 4 ? atoi(argv[4]) : 3;
    static uint32_t learned[4000000];
    int nlearned = 0;
    for (int pass = 0; pass < passes; pass++) {
        const char *err;
        c64 *a = c64_create(img, (uint32_t)size, &err), *b = c64_create(img, (uint32_t)size, &err);
        if (!a) { printf("%s\n", err); return 1; }
        c64_reset(a); c64_reset(b);
        int ok = c64_recompile(a, learned, nlearned, 1);
        printf("pass %d: %s (%s)\n", pass, a->status, ok ? "native" : "interpreter");
        static uint32_t pa[C64_W * C64_H], pb[C64_W * C64_H];
        static int16_t sa[C64_MAX_SAMPLES], sb[C64_MAX_SAMPLES];
        int diffs = 0;
        long samples = 0;
        double sq = 0;
        int peak = 0;
        for (int fr = 0; fr < frames; fr++) {
            c64_set_inputs(a, script(fr)); c64_set_inputs(b, script(fr));
            int na = c64_run_frame(a, pa, sa), nb = c64_run_frame(b, pb, sb);
            samples += na;
            if (getenv("TRACE") && fr % 30 == 0 && pass == 0) printf("    f%d pc %04X $01=%02X d011=%02X d020=%02X owner? cyc %lu\n", fr, a->cpu.pc, a->ram[1], a->vic[0x11], a->vic[0x20], a->cpu.cyc);
            for (int i = 0; i < na; i++) { sq += (double)sa[i] * sa[i]; if (abs(sa[i]) > peak) peak = abs(sa[i]); }
            int dv = memcmp(pa, pb, sizeof pa) != 0, da = na != nb || memcmp(sa, sb, sizeof(int16_t) * (size_t)na);
            int dr = memcmp(a->ram, b->ram, sizeof a->ram) != 0 || memcmp(a->color, b->color, sizeof a->color) != 0;
            if (dv || da || dr || a->cpu.cyc != b->cpu.cyc) {
                if (!diffs) printf("  first difference at frame %d (cyc %lu/%lu pc %04X/%04X) video %d audio %d ram %d\n", fr,
                                   a->cpu.cyc, b->cpu.cyc, a->cpu.pc, b->cpu.pc, dv, da, dr);
                diffs++;
            }
            if (pass == passes - 1 && (fr % 300 == 299 || (fr < 600 && fr % 60 == 59))) {
                char path[512];
                snprintf(path, sizeof path, "%s/frame%05d.ppm", argv[3], fr + 1);
                save_ppm(path, pa);
            }
        }
        static uint32_t fresh[2000000];
        int nf = c64_take_missed(a, fresh, 2000000);
        for (int i = 0; i < nf && nlearned < 4000000; i++) learned[nlearned++] = fresh[i];
        qsort(learned, (size_t)nlearned, sizeof learned[0], cmp_u32);
        int u = 0;
        for (int i = 0; i < nlearned; i++) if (!u || learned[u - 1] != learned[i]) learned[u++] = learned[i];
        nlearned = u;
        { FILE *mf = fopen("/tmp/c64/mem.bin", "wb"); fwrite(a->ram, 1, 65536, mf); fclose(mf); }
        if (a->halted) {
            printf("  halted: %s (pc %04X) stack:", a->error, a->cpu.pc);
            for (int i = 1; i <= 8; i++) printf(" %02X", a->ram[0x100 + ((a->cpu.s + i) & 0xFF)]);
            printf(" $01=%02X\n", a->ram[1]);
            
        }
        printf("  frames differing: %d; interpreter steps %lu; samples/frame %.1f; audio rms %.0f peak %d; learned %d\n", diffs,
               a->interp_steps, (double)samples / frames, samples ? __builtin_sqrt(sq / samples) : 0.0, peak, nlearned);
        c64_destroy(a); c64_destroy(b);
    }
    char path[512];
    snprintf(path, sizeof path, "%s/learned.txt", argv[3]);
    FILE *lf = fopen(path, "w");
    for (int i = 0; i < nlearned; i++) fprintf(lf, "%x\n", learned[i]);
    fclose(lf);
    return 0;
}
