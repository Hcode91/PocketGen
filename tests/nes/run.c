// Host runner for the NES board: plays a ROM headless with scripted input,
// checks the recompiled path against the interpreter frame by frame (video,
// audio, RAM), learns missed entry points over several passes, and writes
// PPM snapshots. Usage: run <rom.nes> <frames> <outdir>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/board/nes.h"

// SCRIPT=file: lines "frame keys" (hex, held from that frame on) replace the default input.
static int nsteps = -1, sf[4096];
static uint32_t sk[4096];

static uint8_t script(int f) {
    if (nsteps < 0) {
        nsteps = 0;
        FILE *s = getenv("SCRIPT") ? fopen(getenv("SCRIPT"), "r") : NULL;
        while (s && nsteps < 4096 && fscanf(s, "%d %x", &sf[nsteps], &sk[nsteps]) == 2) nsteps++;
        if (s) fclose(s);
    }
    if (nsteps > 0) {
        uint32_t k = 0;
        for (int i = 0; i < nsteps && sf[i] <= f; i++) k = sk[i];
        return (uint8_t)k;
    }
    // Press Start now and then, mash A/B and walk around once in game.
    if (f % 120 >= 100 && f % 120 < 106) return NES_START;
    if (f > 900) {
        uint8_t b = 0;
        if ((f / 30) % 4 == 0) b |= NES_RIGHT;
        if ((f / 30) % 4 == 2) b |= NES_LEFT;
        if ((f / 45) % 3 == 1) b |= NES_UP;
        if (f % 16 < 4) b |= NES_A;
        if (f % 23 < 3) b |= NES_B;
        return b;
    }
    return 0;
}

static void save_ppm(const char *path, const uint32_t *px) {
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 %d %d 255\n", NES_W, NES_H);
    for (int i = 0; i < NES_W * NES_H; i++) {
        uint8_t c[3] = {(uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8), (uint8_t)px[i]};
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    static uint8_t img[1 << 20];
    int size = (int)fread(img, 1, sizeof img, f);
    fclose(f);
    int frames = atoi(argv[2]);
    static uint32_t learned[65536];
    int nlearned = 0;
    if (getenv("LEARNED")) {
        FILE *lf = fopen(getenv("LEARNED"), "r");
        unsigned v;
        while (lf && nlearned < (int)(sizeof learned / sizeof learned[0]) && fscanf(lf, "%x", &v) == 1) learned[nlearned++] = v;
        if (lf) fclose(lf);
    }
    for (int pass = 0; pass < 3; pass++) {
        const char *err;
        nes *a = nes_create(img, size, &err), *b = nes_create(img, size, &err);
        if (!a) { printf("%s\n", err); return 1; }
        nes_reset(a); nes_reset(b);
        int ok = nes_recompile(a, learned, nlearned);
        printf("pass %d: %s (%s)\n", pass, a->status_text, ok ? "native" : "interpreter");
        static uint32_t pa[NES_W * NES_H], pb[NES_W * NES_H];
        static int16_t sa[NES_MAX_SAMPLES], sb[NES_MAX_SAMPLES];
        int diffs = 0;
        long samples = 0;
        double sq = 0; int peak = 0;
        for (int fr = 0; fr < frames; fr++) {
            nes_set_pad(a, script(fr)); nes_set_pad(b, script(fr));
            int na = nes_run_frame(a, pa, sa), nb = nes_run_frame(b, pb, sb);
            samples += na;
            for (int i = 0; i < na; i++) { sq += (double)sa[i] * sa[i]; if (abs(sa[i]) > peak) peak = abs(sa[i]); }
            if (na != nb || memcmp(pa, pb, sizeof pa) || memcmp(sa, sb, sizeof(int16_t) * (size_t)na) ||
                memcmp(a->ram, b->ram, sizeof a->ram) || a->cpu.cyc != b->cpu.cyc) {
                if (!diffs) printf("  first difference at frame %d (cyc %lu/%lu pc %04X/%04X)\n", fr, a->cpu.cyc, b->cpu.cyc, a->cpu.pc, b->cpu.pc);
                diffs++;
            }
            if (pass == 2 && (fr % 300 == 299)) {
                char path[512];
                snprintf(path, sizeof path, "%s/frame%05d.ppm", argv[3], fr + 1);
                save_ppm(path, pa);
            }
        }
        static uint32_t fresh[65536];
        int nf = nes_take_missed(a, fresh, 65536);
        for (int i = 0; i < nf; i++) {
            int seen = 0;
            for (int j = 0; j < nlearned; j++) if (learned[j] == fresh[i]) { seen = 1; break; }
            if (!seen) learned[nlearned++] = fresh[i];
        }
        printf("  frames differing native vs interpreter: %d; interpreter steps %lu; samples/frame %.1f; audio rms %.0f peak %d; missed entries now %d\n",
               diffs, a->interp_steps, (double)samples / frames, samples ? __builtin_sqrt(sq / samples) : 0.0, peak, nlearned);
        nes_destroy(a); nes_destroy(b);
    }
    // Learned entry points, for shipping as recompile hints.
    char path[512];
    snprintf(path, sizeof path, "%s/learned.txt", argv[3]);
    FILE *lf = fopen(path, "w");
    for (int i = 0; i < nlearned; i++) fprintf(lf, "%x\n", learned[i]);
    fclose(lf);
    return 0;
}
