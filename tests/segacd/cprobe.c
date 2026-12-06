// Mega-CD probe: boots a .cue headless on the interpreter.
// usage: cprobe <disc.cue> <frames> <outdir>
//   SCRIPT=file "frame keys" (hex MD_* bits held from then on)   SHOTS=a,b,c | every:N
//   EVERY=n  main and sub state every n frames                    DUMPAT=a,b  main RAM, word RAM, PRG-RAM dumps
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
#include "../../app/src/main/cpp/board/segacd.h"
#include "../../app/src/main/cpp/touch/tapmenu.h"

static uint8_t peek(void *b, uint32_t a) { return segacd_peek((segacd *)b, a); }

static int listed(const char *list, int f) {
    if (!list) return 0;
    if (!strncmp(list, "every:", 6)) { int n = atoi(list + 6); return n > 0 && f % n == 0; }
    char key[16];
    snprintf(key, sizeof key, "%d", f);
    size_t n = strlen(key);
    for (const char *p = list; (p = strstr(p, key)); p++)
        if ((p == list || p[-1] == ',') && (p[n] == ',' || !p[n])) return 1;
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    const char *err;
    segacd *s = segacd_create(argv[1], &err);
    if (!s) { printf("error: %s\n", err); return 1; }
    int frames = atoi(argv[2]);
    if (getenv("DYN")) segacd_recompile(s, NULL, 0);
    // MENUS=content id, TAPS=file "frame x y", KEYLOG=1
    if (getenv("MENUS") && !tm_attach(s, getenv("MENUS"), peek)) printf("no menus for %s\n", getenv("MENUS"));
    static int tf[1024], tx[1024], ty[1024];
    int nt = 0;
    FILE *tfp = getenv("TAPS") ? fopen(getenv("TAPS"), "r") : NULL;
    while (tfp && nt < 1024 && fscanf(tfp, "%d %d %d", &tf[nt], &tx[nt], &ty[nt]) == 3) nt++;
    if (tfp) fclose(tfp);
    uint32_t last_extra = 0;
    int last_compiles = 0;
    unsigned long hash = 0;
    static int sf[4096]; static unsigned sk[4096]; int ns = 0;
    FILE *f = getenv("SCRIPT") ? fopen(getenv("SCRIPT"), "r") : NULL;
    while (f && ns < 4096 && fscanf(f, "%d %x", &sf[ns], &sk[ns]) == 2) ns++;
    if (f) fclose(f);
    int every = getenv("EVERY") ? atoi(getenv("EVERY")) : 0;
    static uint32_t px[MD_W * MD_H];
    static int16_t snd[MD_MAX_SAMPLES];
    unsigned keys = 0;
    size_t loglen = 0;
    double sq = 0; long nsamp = 0;
    double t0 = now();
    for (int fr = 0; fr < frames; fr++) {
        if (getenv("TIMING") && fr % 500 == 0 && fr) { printf("f%d: %.2f s\n", fr, now() - t0); t0 = now(); }
        for (int i = 0; i < ns; i++) if (sf[i] == fr) keys = sk[i];
        for (int i = 0; i < nt; i++) if (tf[i] == fr) { tm_tap(s, tx[i], ty[i]); printf("f%d tap %d,%d\n", fr, tx[i], ty[i]); }
        uint32_t extra = getenv("MENUS") ? tm_frame(s) : 0;
        if (getenv("KEYLOG") && extra != last_extra) { printf("f%d keys %x\n", fr, extra); last_extra = extra; }
        segacd_set_pads(s, keys | extra, 0);
        int n = segacd_run_frame(s, px, snd);
        for (int i = 0; i < n; i++) { sq += (double)snd[i] * snd[i]; nsamp++; }
        for (int i = 0; i < MD_W * MD_H; i += 5) hash = hash * 31 + px[i];
        for (int i = 0; i < n; i++) hash = hash * 31 + (uint16_t)snd[i];
        if (getenv("HASHES")) printf("h%d %016lx\n", fr, hash);
        if (s->compiles != last_compiles) { last_compiles = s->compiles; printf("f%d: %s\n", fr, s->status); }
        size_t l = strlen(s->log);
        if (l > loglen) { printf("f%d: %s", fr, s->log + loglen); loglen = l; }
        if (l > sizeof s->log - 400) { s->log[0] = 0; loglen = 0; }
        if (every && fr % every == 0)
            printf("f%d main pc %06X sr %04X | sub pc %06X sr %04X run %d | ret %d dmna %d 1m %d | cmd %04X %04X stat %04X %04X flags %02X/%02X | read %d lba %u buf %d | steps %lu/%lu\n",
                   fr, s->md->cpu.pc, s->md->cpu.sr, s->sub.pc, s->sub.sr, s->sub_running, s->ret, s->dmna, s->mode_1m,
                   s->comm_cmd[0], s->comm_cmd[1], s->comm_stat[0], s->comm_stat[1], s->comm_main, s->comm_sub,
                   s->reading, s->read_lba, s->buf_count, s->interp_sub, s->hle_calls);
        if (listed(getenv("SHOTS"), fr)) {
            char p[512];
            snprintf(p, sizeof p, "%s/f%05d.ppm", argv[3], fr);
            FILE *o = fopen(p, "wb");
            fprintf(o, "P6 %d %d 255\n", MD_W, MD_H);
            for (int i = 0; i < MD_W * MD_H; i++) { fputc(px[i] >> 16 & 255, o); fputc(px[i] >> 8 & 255, o); fputc(px[i] & 255, o); }
            fclose(o);
        }
        if (getenv("DUMPMAIN") && fr >= atoi(getenv("DUMPFROM") ? getenv("DUMPFROM") : "0")) {  // main RAM every frame
            static FILE *dm;
            if (!dm) dm = fopen(getenv("DUMPMAIN"), "wb");
            fwrite(s->md->ram, 1, 0x10000, dm);
            fwrite(s->md->vram, 1, 0x10000, dm);
        }
        if (listed(getenv("DUMPAT"), fr)) {
            char p[512];
            snprintf(p, sizeof p, "%s/m%05d.bin", argv[3], fr);
            FILE *o = fopen(p, "wb");
            fwrite(s->md->ram, 1, 0x10000, o);
            fwrite(s->wram, 1, 0x40000, o);
            fwrite(s->prg, 1, 0x80000, o);
            fclose(o);
        }
    }
    if (getenv("HINTSOUT")) {
        static uint32_t hb[262144];
        int c = segacd_take_missed(s, hb, 262144);
        FILE *o = fopen(getenv("HINTSOUT"), "w");
        for (int i = 0; i < c; i++) fprintf(o, "%x\n", hb[i]);
        fclose(o);
        printf("hints %d\n", c);
    }
    printf("hash %016lx interp %lu/%lu\n", hash, s->interp_main, s->interp_sub);
    printf("end: main pc %06X sub pc %06X, audio rms %.0f, host calls %lu\n", s->md->cpu.pc, s->sub.pc, nsamp ? __builtin_sqrt(sq / nsamp) : 0.0, s->hle_calls);
    segacd_destroy(s);
    return 0;
}
