// Host runner for the WWF WrestleFest board: loads the "wwfwfest" set from a
// folder, plays headless with scripted input, checks recompiled code against
// the interpreters frame by frame, learns missed entry points over passes and
// writes PPM snapshots. Usage: run <romdir> <frames> <outdir>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/board/wwfwfest.h"
wwfwfest *wf_load(const char *dir);  // load.c

static uint32_t script(int f) {
    if (f >= 600 && f < 606) return WF_COIN;
    if (f >= 700 && f < 706) return WF_START;
    if (f > 800) {
        uint32_t b = 0;
        if ((f / 40) % 4 == 0) b |= WF_RIGHT;
        if ((f / 40) % 4 == 2) b |= WF_LEFT;
        if ((f / 50) % 3 == 1) b |= WF_UP;
        if (f % 18 < 4) b |= WF_B1;
        if (f % 27 < 3) b |= WF_B2;
        if (f % 300 < 6) b |= WF_START;
        return b;
    }
    return 0;
}

static void save_ppm(const char *path, const uint32_t *px) {
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 %d %d 255\n", WF_W, WF_H);
    for (int i = 0; i < WF_W * WF_H; i++) {
        uint8_t c[3] = {(uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8), (uint8_t)px[i]};
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    int frames = atoi(argv[2]);
    int passes = argc > 4 ? atoi(argv[4]) : 3;
    static uint32_t learned[200000];
    int nlearned = 0;
    for (int pass = 0; pass < passes; pass++) {
        wwfwfest *a = wf_load(argv[1]), *b = wf_load(argv[1]);
        if (!a || !b) return 1;
        wwfwfest_reset(a); wwfwfest_reset(b);
        int ok = wwfwfest_recompile(a, learned, nlearned, 1);
        printf("pass %d: %s (%s)\n", pass, a->status, ok ? "native" : "interpreter");
        static uint32_t pa[WF_W * WF_H], pb[WF_W * WF_H];
        static int16_t sa[WF_MAX_SAMPLES], sb[WF_MAX_SAMPLES];
        int diffs = 0;
        long samples = 0;
        double sq = 0;
        int peak = 0;
        for (int fr = 0; fr < frames; fr++) {
            wwfwfest_set_inputs(a, script(fr)); wwfwfest_set_inputs(b, script(fr));
            int na = wwfwfest_run_frame(a, pa, sa), nb = wwfwfest_run_frame(b, pb, sb);
            samples += na;
            for (int i = 0; i < na; i++) { sq += (double)sa[i] * sa[i]; if (abs(sa[i]) > peak) peak = abs(sa[i]); }
            int dv = memcmp(pa, pb, sizeof pa) != 0, da = na != nb || memcmp(sa, sb, sizeof(int16_t) * (size_t)na);
            int dr = memcmp(a->work_ram, b->work_ram, sizeof a->work_ram) != 0 || memcmp(a->z80_ram, b->z80_ram, sizeof a->z80_ram) != 0;
            if (dv || da || dr || a->cpu.cyc != b->cpu.cyc || a->snd.cyc != b->snd.cyc) {
                if (!diffs) printf("  first difference at frame %d (cyc %lu/%lu pc %06X/%06X z80 %lu/%lu) video %d audio %d ram %d\n",
                                   fr, a->cpu.cyc, b->cpu.cyc, a->cpu.pc, b->cpu.pc, a->snd.cyc, b->snd.cyc, dv, da, dr);
                diffs++;
            }
            if (pass == passes - 1 && fr % 300 == 299) {
                char path[512];
                snprintf(path, sizeof path, "%s/frame%05d.ppm", argv[3], fr + 1);
                save_ppm(path, pa);
            }
        }
        static uint32_t fresh[200000];
        int nf = wwfwfest_take_missed(a, fresh, 200000);
        for (int i = 0; i < nf; i++) {
            int seen = 0;
            for (int j = 0; j < nlearned; j++) if (learned[j] == fresh[i]) { seen = 1; break; }
            if (!seen) learned[nlearned++] = fresh[i];
        }
        printf("  frames differing: %d; interpreter steps %lu/%lu; samples/frame %.1f; audio rms %.0f peak %d; learned %d\n",
               diffs, a->interp_steps, a->snd_interp_steps, (double)samples / frames, samples ? __builtin_sqrt(sq / samples) : 0.0, peak, nlearned);
        wwfwfest_destroy(a); wwfwfest_destroy(b);
    }
    char path[512];
    snprintf(path, sizeof path, "%s/learned.txt", argv[3]);
    FILE *lf = fopen(path, "w");
    for (int i = 0; i < nlearned; i++) fprintf(lf, "%x\n", learned[i]);
    fclose(lf);
    return 0;
}
