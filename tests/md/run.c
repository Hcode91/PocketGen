// Host runner for the Mega Drive board: plays a cartridge headless with scripted
// input, checks the recompiled path against the interpreter frame by frame
// (video, audio, RAM), learns missed entry points over passes, writes PPMs.
// Usage: run <rom.md> <frames> <outdir> [passes]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/board/md.h"

// SCRIPT=file: lines "frame keys" (hex, held from that frame on) replace the default input.
static int nsteps = -1, sf[4096];
static uint32_t sk[4096];

static uint32_t script(int f) {
    if (nsteps < 0) {
        nsteps = 0;
        FILE *s = getenv("SCRIPT") ? fopen(getenv("SCRIPT"), "r") : NULL;
        while (s && nsteps < 4096 && fscanf(s, "%d %x", &sf[nsteps], &sk[nsteps]) == 2) nsteps++;
        if (s) fclose(s);
    }
    if (nsteps > 0) {
        uint32_t k = 0;
        for (int i = 0; i < nsteps && sf[i] <= f; i++) k = sk[i];
        return (uint32_t)k;
    }
    // through the menus of Cutie Suzuki no Ringside Angel into a match, then mash
    static const int at[][2] = {{900, MD_START}, {1100, MD_START}, {1400, MD_A}, {1500, MD_A}, {3200, MD_A}, {3300, MD_START}};
    for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) if (f >= at[i][0] && f < at[i][0] + 6) return (uint32_t)at[i][1];
    if (f > 3500) {
        uint32_t b = 0;
        if ((f / 30) % 4 == 0) b |= MD_RIGHT;
        if ((f / 30) % 4 == 2) b |= MD_LEFT;
        if ((f / 45) % 3 == 1) b |= MD_DOWN;
        if (f % 16 < 4) b |= MD_B;
        if (f % 23 < 3) b |= MD_A;
        if (f % 29 < 3) b |= MD_C;
        if (f % 300 < 4) b |= MD_START;
        return b;
    }
    return 0;
}

static void save_ppm(const char *path, const uint32_t *px) {
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 %d %d 255\n", MD_W, MD_H);
    for (int i = 0; i < MD_W * MD_H; i++) {
        uint8_t c[3] = {(uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8), (uint8_t)px[i]};
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    static uint8_t img[1 << 23];
    int size = (int)fread(img, 1, sizeof img, f);
    fclose(f);
    int frames = atoi(argv[2]);
    int passes = argc > 4 ? atoi(argv[4]) : 3;
    static uint32_t learned[200000];
    int nlearned = 0;
    if (getenv("LEARNED")) {
        FILE *lf = fopen(getenv("LEARNED"), "r");
        unsigned v;
        while (lf && nlearned < (int)(sizeof learned / sizeof learned[0]) && fscanf(lf, "%x", &v) == 1) learned[nlearned++] = v;
        if (lf) fclose(lf);
    }
    for (int pass = 0; pass < passes; pass++) {
        const char *err;
        md *a = md_create(img, size, &err), *b = md_create(img, size, &err);
        if (!a) { printf("%s\n", err); return 1; }
        md_reset(a); md_reset(b);
        int ok = md_recompile(a, learned, nlearned, 1);
        printf("pass %d: %s (%s)\n", pass, a->status, ok ? "native" : "interpreter");
        static uint32_t pa[MD_W * MD_H], pb[MD_W * MD_H];
        static int16_t sa[MD_MAX_SAMPLES], sb[MD_MAX_SAMPLES];
        int diffs = 0;
        long samples = 0;
        double sq = 0;
        int peak = 0;
        for (int fr = 0; fr < frames; fr++) {
            md_set_pads(a, script(fr), 0); md_set_pads(b, script(fr), 0);
            int na = md_run_frame(a, pa, sa), nb = md_run_frame(b, pb, sb);
            samples += na;
            for (int i = 0; i < na; i++) { sq += (double)sa[i] * sa[i]; if (abs(sa[i]) > peak) peak = abs(sa[i]); }
            int dv = memcmp(pa, pb, sizeof pa) != 0, da = na != nb || memcmp(sa, sb, sizeof(int16_t) * (size_t)na);
            int dr = memcmp(a->ram, b->ram, sizeof a->ram) != 0 || memcmp(a->vram, b->vram, sizeof a->vram) != 0;
            if (dv || da || dr || a->cpu.cyc != b->cpu.cyc) {
                if (!diffs) printf("  first difference at frame %d (cyc %lu/%lu pc %06X/%06X) video %d audio %d ram %d\n", fr,
                                   a->cpu.cyc, b->cpu.cyc, a->cpu.pc, b->cpu.pc, dv, da, dr);
                diffs++;
            }
            if (pass == passes - 1 && (fr % 300 == 299 || (fr < 600 && fr % 60 == 59))) {
                char path[512];
                snprintf(path, sizeof path, "%s/frame%05d.ppm", argv[3], fr + 1);
                save_ppm(path, pa);
            }
        }
        static uint32_t fresh[200000];
        int nf = md_take_missed(a, fresh, 200000);
        for (int i = 0; i < nf; i++) {
            int seen = 0;
            for (int j = 0; j < nlearned; j++) if (learned[j] == fresh[i]) { seen = 1; break; }
            if (!seen) learned[nlearned++] = fresh[i];
        }
        printf("  frames differing: %d; interpreter steps %lu; samples/frame %.1f; audio rms %.0f peak %d; learned %d\n", diffs,
               a->interp_steps, (double)samples / frames, samples ? __builtin_sqrt(sq / samples) : 0.0, peak, nlearned);
        md_destroy(a); md_destroy(b);
    }
    char path[512];
    snprintf(path, sizeof path, "%s/learned.txt", argv[3]);
    FILE *lf = fopen(path, "w");
    for (int i = 0; i < nlearned; i++) fprintf(lf, "%x\n", learned[i]);
    fclose(lf);
    return 0;
}
