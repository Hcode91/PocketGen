// Host runner for the WWF Superstars board: loads a ROM set from a folder
// (wwfsstar or wwfsstarb file names), plays headless with scripted input,
// checks recompiled code against the interpreters frame by frame (video,
// audio, RAM), learns missed entry points over passes and writes PPM snapshots.
// Usage: run <romdir> <frames> <outdir>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/board/wwfsstar.h"

typedef struct { const char *name; int region; uint32_t offset, size; int step; } romfile;
enum { MAIN, AUDIO, OKI, FG, SPR, BG };

static const romfile eu[] = {
    {"24ac-0_j-1.34", MAIN, 0, 0x20000, 2}, {"24ad-0_j-1.35", MAIN, 1, 0x20000, 2},
    {"24ab-0.12", AUDIO, 0, 0x8000, 1},
    {"24a9-0.46", OKI, 0, 0x20000, 1}, {"24j8-0.45", OKI, 0x20000, 0x20000, 1},
    {"24aa-0.58", FG, 0, 0x20000, 1},
    {"c951.114", SPR, 0, 0x80000, 1}, {"24j4-0.115", SPR, 0x80000, 0x40000, 1}, {"24j5-0.116", SPR, 0xC0000, 0x40000, 1},
    {"c950.117", SPR, 0x100000, 0x80000, 1}, {"24j2-0.118", SPR, 0x180000, 0x40000, 1}, {"24j3-0.119", SPR, 0x1C0000, 0x40000, 1},
    {"24j7-0.113", BG, 0, 0x40000, 1}, {"24j6-0.112", BG, 0x40000, 0x40000, 1}, {0, 0, 0, 0, 0}};

static romfile boot[64];
static void make_boot(void) {
    int n = 0;
    boot[n++] = (romfile){"wwfs08.bin", MAIN, 0, 0x10000, 2};
    boot[n++] = (romfile){"wwfs10.bin", MAIN, 0x20000, 0x10000, 2};
    boot[n++] = (romfile){"wwfs07.bin", MAIN, 1, 0x10000, 2};
    boot[n++] = (romfile){"wwfs09.bin", MAIN, 0x20001, 0x10000, 2};
    boot[n++] = (romfile){"wwfs01.bin", AUDIO, 0, 0x8000, 1};
    static const char *oki[] = {"wwfs02.bin", "wwfs04.bin", "wwfs03.bin", "wwfs05.bin"};
    for (int i = 0; i < 4; i++) boot[n++] = (romfile){oki[i], OKI, (uint32_t)i * 0x10000, 0x10000, 1};
    boot[n++] = (romfile){"wwfs06.bin", FG, 0, 0x10000, 1};
    boot[n++] = (romfile){"wwfs11.bin", FG, 0x10000, 0x10000, 1};
    static const int spr[] = {39, 38, 37, 36, 43, 42, 41, 40, 19, 18, 17, 16, 15, 14, 13, 12,
                              27, 26, 25, 24, 23, 22, 21, 20, 35, 34, 33, 32, 31, 30, 29, 28};
    static char names[48][16];
    for (int i = 0; i < 32; i++) { snprintf(names[i], 16, "wwfs%02d.bin", spr[i]); boot[n++] = (romfile){names[i], SPR, (uint32_t)i * 0x10000, 0x10000, 1}; }
    for (int i = 0; i < 8; i++) { snprintf(names[32 + i], 16, "wwfs%02d.bin", 51 - i); boot[n++] = (romfile){names[32 + i], BG, (uint32_t)i * 0x10000, 0x10000, 1}; }
    boot[n] = (romfile){0, 0, 0, 0, 0};
}

static int load(wwfsstar *w, const char *dir) {
    uint8_t *regions[6] = {w->maincpu, w->audiocpu, w->oki_rom, w->fgtiles, w->sprites, w->bgtiles};
    char p[512];
    snprintf(p, sizeof p, "%s/wwfs01.bin", dir);
    FILE *t = fopen(p, "rb");
    const romfile *set = eu;
    if (t) { fclose(t); make_boot(); set = boot; }
    static uint8_t buf[0x80000];
    for (const romfile *r = set; r->name; r++) {
        snprintf(p, sizeof p, "%s/%s", dir, r->name);
        FILE *f = fopen(p, "rb");
        if (!f || fread(buf, 1, r->size, f) != r->size) { printf("missing %s\n", p); return 0; }
        fclose(f);
        for (uint32_t i = 0; i < r->size; i++) regions[r->region][r->offset + i * (uint32_t)r->step] = buf[i];
    }
    printf("loaded %s set\n", set == eu ? "wwfsstar" : "wwfsstarb");
    return 1;
}

static uint32_t script(int f) {
    if (f >= 600 && f < 606) return WWF_COIN;
    if (f >= 700 && f < 706) return WWF_START_A;
    if (f > 800) {
        uint32_t b = 0;
        if ((f / 40) % 4 == 0) b |= WWF_RIGHT;
        if ((f / 40) % 4 == 2) b |= WWF_LEFT;
        if ((f / 50) % 3 == 1) b |= WWF_UP;
        if (f % 18 < 4) b |= WWF_B1;
        if (f % 27 < 3) b |= WWF_B2;
        if (f % 300 < 6) b |= WWF_START_A;
        return b;
    }
    return 0;
}

static void save_ppm(const char *path, const uint32_t *px) {
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 %d %d 255\n", WWF_W, WWF_H);
    for (int i = 0; i < WWF_W * WWF_H; i++) {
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
        wwfsstar *a = wwfsstar_create(), *b = wwfsstar_create();
        if (!load(a, argv[1]) || !load(b, argv[1])) return 1;
        wwfsstar_reset(a); wwfsstar_reset(b);
        int ok = wwfsstar_recompile(a, learned, nlearned, 1);
        printf("pass %d: %s (%s)\n", pass, a->status, ok ? "native" : "interpreter");
        static uint32_t pa[WWF_W * WWF_H], pb[WWF_W * WWF_H];
        static int16_t sa[WWF_MAX_SAMPLES], sb[WWF_MAX_SAMPLES];
        int diffs = 0;
        long samples = 0;
        double sq = 0;
        int peak = 0;
        for (int fr = 0; fr < frames; fr++) {
            wwfsstar_set_inputs(a, script(fr)); wwfsstar_set_inputs(b, script(fr));
            int na = wwfsstar_run_frame(a, pa, sa), nb = wwfsstar_run_frame(b, pb, sb);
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
        int nf = wwfsstar_take_missed(a, fresh, 200000);
        for (int i = 0; i < nf; i++) {
            int seen = 0;
            for (int j = 0; j < nlearned; j++) if (learned[j] == fresh[i]) { seen = 1; break; }
            if (!seen) learned[nlearned++] = fresh[i];
        }
        printf("  frames differing: %d; interpreter steps %lu/%lu; samples/frame %.1f; audio rms %.0f peak %d; learned %d\n",
               diffs, a->interp_steps, a->snd_interp_steps, (double)samples / frames, samples ? __builtin_sqrt(sq / samples) : 0.0, peak, nlearned);
        wwfsstar_destroy(a); wwfsstar_destroy(b);
    }
    char path[512];
    snprintf(path, sizeof path, "%s/learned.txt", argv[3]);
    FILE *lf = fopen(path, "w");
    for (int i = 0; i < nlearned; i++) fprintf(lf, "%x\n", learned[i]);
    fclose(lf);
    return 0;
}
