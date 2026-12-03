// Host runner for the DOS board: plays a game headless with a scripted key
// sequence, three passes: native vs interpreter frame by frame, learning
// entry points the recompiler missed and feeding them back.
// usage: run <game dir> <exe> <frames> <outdir>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/board/dos.h"

// MicroLeague Wrestling: Tandy, through the menus (player 1 on the keyboard,
// player 2 on the computer), into a match, picking moves.
static void script(dos *s, int f) {
    static const struct { int f; uint8_t sc; } keys[] = {
        {100, 0x03}, {104, 0x83}, {700, 0x1C}, {704, 0x9C}, {1000, 0x1C}, {1004, 0x9C}, {1300, 0x1C}, {1304, 0x9C},
        {1700, 0x1C}, {1704, 0x9C},
    };
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) if (keys[i].f == f) dos_key(s, keys[i].sc);
    uint32_t in = 0;
    if (f >= 2000 && f < 2006) in = DOS_F3;
    if (f >= 2100 && f < 2106) in = DOS_F4;
    if (f >= 2200 && f < 2206) in = DOS_F5;
    if (f >= 3000 && f < 5400 && f % 150 < 4) in = DOS_SELECT;
    if (f >= 5400) {
        if (f % 50 < 4) in |= DOS_DOWN;
        if (f % 400 >= 300 && f % 400 < 304) in |= DOS_SELECT;
        if (f % 1000 >= 700 && f % 1000 < 704) in |= DOS_UP;
    }
    dos_set_inputs(s, in);
}

static void ppm(const char *p, const uint32_t *px) {
    FILE *f = fopen(p, "wb"); fprintf(f, "P6 %d %d 255\n", DOS_W, DOS_H);
    for (int i = 0; i < DOS_W * DOS_H; i++) { fputc(px[i] >> 16 & 255, f); fputc(px[i] >> 8 & 255, f); fputc(px[i] & 255, f); }
    fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 5) return 2;
    int frames = atoi(argv[3]);
    static uint32_t learned[1 << 16];
    int nlearned = 0;
    for (int pass = 0; pass < 3; pass++) {
        const char *err;
        dos *a = dos_create(argv[1], argv[2], &err), *b = dos_create(argv[1], argv[2], &err);
        if (!a || !b) { printf("error: %s\n", err); return 1; }
        dos_recompile(a, learned, nlearned);
        printf("pass %d: %s (%s)\n", pass, a->status_text, a->native_ok ? "native" : "interpreter");
        static uint32_t pa[DOS_W * DOS_H], pb[DOS_W * DOS_H];
        static int16_t sa[2048], sb[2048];
        int diffs = 0;
        double rms = 0; long ns = 0;
        for (int f = 0; f < frames; f++) {
            script(a, f); script(b, f);
            int na = dos_run_frame(a, pa, sa), nb = dos_run_frame(b, pb, sb);
            for (int i = 0; i < na; i++) { rms += (double)sa[i] * sa[i]; ns++; }
            if (na != nb || memcmp(pa, pb, sizeof pa) || memcmp(sa, sb, sizeof(int16_t) * (size_t)na) ||
                memcmp(a->mem, b->mem, 0xA0000) || a->cpu.cyc != b->cpu.cyc || memcmp(a->cpu.r, b->cpu.r, sizeof a->cpu.r) || a->cpu.ip != b->cpu.ip) {
                if (!diffs) {
                    printf("  first difference at frame %d (cyc %lu/%lu %04X:%04X/%04X:%04X) video %d audio %d/%d\n", f, a->cpu.cyc, b->cpu.cyc,
                           a->cpu.sreg[CS], a->cpu.ip, b->cpu.sreg[CS], b->cpu.ip, memcmp(pa, pb, sizeof pa) != 0, na, nb);
                    for (int i = 0; i < 0xA0000; i++) if (a->mem[i] != b->mem[i]) { printf("    mem %05X: %02X vs %02X\n", i, a->mem[i], b->mem[i]); break; }
                }
                diffs++;
            }
            if (pass == 1 && f % 900 == 899) { char p[512]; snprintf(p, sizeof p, "%s/frame%05d.ppm", argv[4], f + 1); ppm(p, pa); }
        }
        printf("  frames differing native vs interpreter: %d; interpreter steps %lu; audio rms %.0f; hle %lu\n", diffs, a->interp_steps,
               ns ? __builtin_sqrt(rms / ns) : 0.0, a->hle_calls);
        uint32_t got[1 << 16];
        int n = dos_take_missed(a, got, 1 << 16);
        for (int i = 0; i < n && nlearned < (1 << 16); i++) {
            int seen = 0;
            for (int j = 0; j < nlearned; j++) if (learned[j] == got[i]) { seen = 1; break; }
            if (!seen) learned[nlearned++] = got[i];
        }
        printf("  missed entries now %d\n", nlearned);
        dos_destroy(a);
        dos_destroy(b);
    }
    char p[512];
    snprintf(p, sizeof p, "%s/learned.txt", argv[4]);
    FILE *f = fopen(p, "w");
    for (int i = 0; i < nlearned; i++) fprintf(f, "%08X\n", learned[i]);
    fclose(f);
    return 0;
}
