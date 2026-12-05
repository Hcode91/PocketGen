// Investigation runner for the Amiga board: interpreter, scripted inputs,
// snapshots, the board's log, memory dumps and an instruction trace.
// usage: aprobe <disk.adf> <frames> <outdir>
//   INPUTS=file  lines "frame bits" (hex AMIGA_* bits, held from then on)
//   SHOTS=a,b    frames to save as PPM; DUMPAT=a,b chip RAM dumps
//   EVERY=n      print PC and chip state every n frames
//   TRACEAT=f TRACEN=n  print n instructions from frame f (stderr)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/board/amiga.h"
#include "../../app/src/main/cpp/touch/tapmenu.h"

static uint8_t peek(void *b, uint32_t addr) { return amiga_peek((amiga *)b, addr); }

static int listed(const char *list, int f) {
    if (!list) return 0;
    char key[16];
    snprintf(key, sizeof key, "%d", f);
    const char *p = list;
    size_t n = strlen(key);
    while ((p = strstr(p, key))) {
        if ((p == list || p[-1] == ',') && (p[n] == ',' || !p[n])) return 1;
        p++;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    static uint8_t adf[AMIGA_ADF];
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    long size = (long)fread(adf, 1, sizeof adf, f);
    fclose(f);
    const char *err;
    amiga *a = amiga_create(adf, size, &err);
    if (!a) { printf("error: %s\n", err); return 1; }
    int frames = atoi(argv[2]);
    if (getenv("DYN")) amiga_recompile(a, NULL, 0);
    // TAPS=file: lines "frame x y" (taps on the picture); MENUS=content id
    int has_menus = getenv("MENUS") ? tm_attach(a, getenv("MENUS"), peek) : 0;
    static int tf[1024], tx[1024], ty[1024];
    int nt = 0;
    FILE *tfp = getenv("TAPS") ? fopen(getenv("TAPS"), "r") : NULL;
    while (tfp && nt < 1024 && fscanf(tfp, "%d %d %d", &tf[nt], &tx[nt], &ty[nt]) == 3) nt++;
    if (tfp) fclose(tfp);
    unsigned long hash = 0;
    int last_compiles = 0;
    static int inf[4096];
    static unsigned inb[4096];
    int ni = 0;
    f = getenv("INPUTS") ? fopen(getenv("INPUTS"), "r") : NULL;
    while (f && ni < 4096 && fscanf(f, "%d %x", &inf[ni], &inb[ni]) == 2) ni++;
    if (f) fclose(f);
    int every = getenv("EVERY") ? atoi(getenv("EVERY")) : 0;
    static uint32_t px[AMIGA_W * AMIGA_H];
    static int16_t snd[4096];
    uint32_t bits = 0;
    double sq = 0; long ns = 0;
    size_t loglen = 0;
    for (int fr = 0; fr < frames; fr++) {
        for (int i = 0; i < ni; i++) if (inf[i] == fr) bits = inb[i];
        for (int i = 0; i < nt; i++) if (tf[i] == fr) tm_tap(a, tx[i], ty[i]);
        amiga_set_inputs(a, bits | (has_menus ? tm_frame(a) : 0));
        if (getenv("TRACEAT") && fr == atoi(getenv("TRACEAT"))) a->trace = getenv("TRACEN") ? atol(getenv("TRACEN")) : 2000;
        int n = amiga_run_frame(a, px, snd);
        for (int i = 0; i < n; i++) { sq += (double)snd[i] * snd[i]; ns++; }
        for (int i = 0; i < AMIGA_W * AMIGA_H; i += 7) hash = hash * 31 + px[i];
        for (int i = 0; i < n; i++) hash = hash * 31 + (uint16_t)snd[i];
        if (getenv("HASHES")) printf("h%d %016lx\n", fr, hash);
        if (a->compiles != last_compiles) { last_compiles = a->compiles; printf("f%d: %s\n", fr, a->status); }
        size_t l = strlen(a->log);
        if (l > loglen) { printf("f%d: %s", fr, a->log + loglen); loglen = l; }
        if (l > sizeof a->log - 400) { a->log[0] = 0; loglen = 0; }
        if (every && fr % every == 0)
            printf("f%d pc %06X sr %04X dmacon %04X intena %04X intreq %04X bplcon0 %04X cop1lc %06X cyl %d motor %d steps %lu\n", fr,
                   a->cpu.pc, a->cpu.sr, a->dmacon, a->intena, a->intreq, a->bplcon0, a->cop1lc, a->cyl, a->motor, a->interp_steps);
        if (getenv("WATCH")) {  // print when the byte changes: WATCH=hexaddr
            static int last = -1;
            int v = amiga_peek(a, (uint32_t)strtoul(getenv("WATCH"), NULL, 16));
            if (v != last) { printf("f%d watch %02X\n", fr, v); last = v; }
        }
        if (listed(getenv("SHOTS"), fr)) {
            char p[512];
            snprintf(p, sizeof p, "%s/f%05d.ppm", argv[3], fr);
            FILE *o = fopen(p, "wb");
            fprintf(o, "P6 %d %d 255\n", AMIGA_W, AMIGA_H);
            for (int i = 0; i < AMIGA_W * AMIGA_H; i++) { fputc(px[i] >> 16 & 255, o); fputc(px[i] >> 8 & 255, o); fputc(px[i] & 255, o); }
            fclose(o);
        }
        if (listed(getenv("DUMPAT"), fr)) {
            char p[512];
            snprintf(p, sizeof p, "%s/m%05d.bin", argv[3], fr);
            FILE *o = fopen(p, "wb");
            fwrite(a->chip, 1, AMIGA_CHIP, o);
            fclose(o);
        }
    }
    printf("hash %016lx, translated %d, changes %d\n", hash, a->translated, a->code_changes);
    printf("end: pc %06X sr %04X, audio rms %.0f, hle %lu, steps %lu\n", a->cpu.pc, a->cpu.sr, ns ? __builtin_sqrt(sq / ns) : 0.0, a->hle_calls, a->interp_steps);
    return 0;
}
