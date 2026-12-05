// Investigation runner for the DOS board: interpreter only, scripted keys and
// taps, snapshots, the board's log and service counts.
// usage: dprobe <game dir> <exe> <frames> <outdir>
//   KEYS=file   lines "frame scancode" (hex scancode; 80 bit = release)
//   TAPS=file   lines "frame x y" (DOS_W x DOS_H coordinates)
//   SHOTS=a,b   frames to save as PPM
//   EVERY=n     also print CS:IP every n frames
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/board/dos.h"
#include "../../app/src/main/cpp/touch/tapmenu.h"

static uint8_t peek(void *b, uint32_t a) { return ((dos *)b)->mem[a & 0xFFFFF]; }
#define K(bit, sc) ((uint32_t)(bit) | (uint32_t)(sc) << 16)

static void ppm(const char *p, const uint32_t *px) {
    FILE *f = fopen(p, "wb");
    fprintf(f, "P6 %d %d 255\n", DOS_W, DOS_H);
    for (int i = 0; i < DOS_W * DOS_H; i++) { fputc(px[i] >> 16 & 255, f); fputc(px[i] >> 8 & 255, f); fputc(px[i] & 255, f); }
    fclose(f);
}

static uint8_t (*orig_in)(x86 *, uint16_t);
static void (*orig_out)(x86 *, uint16_t, uint8_t);
static void (*orig_vwr)(x86 *, uint32_t, uint8_t);
static int (*orig_ack)(x86 *);
static unsigned long acks[256];
static int w_ack(x86 *z) { int v = orig_ack(z); if (v >= 0) acks[v]++; return v; }
static unsigned long pin[0x400], pout[0x400], vwrites;
static uint8_t w_in(x86 *z, uint16_t p) { pin[p & 0x3FF]++; return orig_in(z, p); }
static void w_out(x86 *z, uint16_t p, uint8_t v) { pout[p & 0x3FF]++; orig_out(z, p, v); }
static void w_vwr(x86 *z, uint32_t a, uint8_t v) { vwrites++; orig_vwr(z, a, v); }

int main(int argc, char **argv) {
    if (argc < 5) return 2;
    int frames = atoi(argv[3]);
    const char *err;
    dos *s = dos_create(argv[1], argv[2], &err);
    if (!s) { printf("error: %s\n", err); return 1; }
    s->trace_hle = getenv("TRACEHLE") != NULL;
    // PROFILE=wm91 / ert: the keys the app sets for those games
    const char *prof = getenv("PROFILE") ? getenv("PROFILE") : "";
    if (!strcmp(prof, "wm91")) {
        static const uint32_t k[] = {K(DOS_UP, 0x10), K(DOS_DOWN, 0x1E), K(DOS_LEFT, 0x18), K(DOS_RIGHT, 0x19), K(DOS_SELECT, 0x39), K(DOS_ESC, 1)};
        dos_set_keymap(s, k, 6); dos_set_joystick(s, 0);
    } else if (!strcmp(prof, "ert")) {
        static const uint32_t k[] = {K(DOS_UP, 0x48), K(DOS_DOWN, 0x50), K(DOS_LEFT, 0x4B), K(DOS_RIGHT, 0x4D), K(DOS_SELECT, 0x39), K(DOS_KEY1, 0x1C), K(DOS_ESC, 1)};
        dos_set_keymap(s, k, 7);
    }
    int menus = getenv("MENUS") ? tm_attach(s, getenv("MENUS"), peek) : 0;
    if (getenv("CPU286")) dos_set_cpu(s, 1);
    if (getenv("DYN")) { dos_set_dynamic_code(s, 1); dos_recompile(s, NULL, 0); }
    if (getenv("SPEED")) dos_set_speed(s, atoi(getenv("SPEED")));
    orig_ack = s->cpu.irq_ack; s->cpu.irq_ack = w_ack;
    orig_in = s->cpu.port_in; s->cpu.port_in = w_in;
    orig_out = s->cpu.port_out; s->cpu.port_out = w_out;
    orig_vwr = s->cpu.vga_wr; s->cpu.vga_wr = w_vwr;
    static int kf[4096], tf[4096], tx[4096], ty[4096];
    static unsigned kc[4096];
    int nk = 0, nt = 0;
    FILE *f = getenv("KEYS") ? fopen(getenv("KEYS"), "r") : NULL;
    while (f && nk < 4096 && fscanf(f, "%d %x", &kf[nk], &kc[nk]) == 2) nk++;
    if (f) fclose(f);
    f = getenv("TAPS") ? fopen(getenv("TAPS"), "r") : NULL;
    while (f && nt < 4096 && fscanf(f, "%d %d %d", &tf[nt], &tx[nt], &ty[nt]) == 3) nt++;
    if (f) fclose(f);
    const char *shots = getenv("SHOTS") ? getenv("SHOTS") : "";
    int every = getenv("EVERY") ? atoi(getenv("EVERY")) : 0;
    static uint32_t px[DOS_W * DOS_H];
    static int16_t snd[4096];
    size_t loglen = 0;
    double sq = 0; long nsamp = 0;
    for (int fr = 0; fr < frames && !s->exited; fr++) {
        for (int i = 0; i < nk; i++) if (kf[i] == fr) dos_key(s, (uint8_t)kc[i]);
        for (int i = 0; i < nt; i++) if (tf[i] == fr) { if (menus) tm_tap(s, tx[i], ty[i]); else dos_touch(s, tx[i], ty[i]); if (getenv("KEYLOG")) printf("f%d tap %d,%d\n", fr, tx[i], ty[i]); }
        if (menus) {
            uint32_t k = tm_frame(s);
            static uint32_t lastk; static const char *lastm;
            const char *am = tm_active(s);
            if (getenv("KEYLOG") && (k != lastk || am != lastm)) printf("f%d menu %s keys %X\n", fr, am ? am : "-", k);
            lastk = k; lastm = am;
            dos_set_inputs(s, k);
        }
        if (getenv("TRACEAT") && fr == atoi(getenv("TRACEAT"))) s->trace = getenv("TRACEN") ? atol(getenv("TRACEN")) : 2000;
        int ns = dos_run_frame(s, px, snd);
        static FILE *wav;
        if (getenv("WAV") && !wav) wav = fopen(getenv("WAV"), "wb");
        if (wav) fwrite(snd, 2, (size_t)ns, wav);
        for (int i = 0; i < ns; i++) { sq += (double)snd[i] * snd[i]; nsamp++; }
        size_t n = strlen(s->log);
        if (n > loglen) { printf("f%d: %s", fr, s->log + loglen); loglen = n; }
        if (n > sizeof s->log - 400) { s->log[0] = 0; loglen = 0; }
        if (getenv("PEEK")) {
            // PEEK=a,b,...: linear addresses (hex); prints changes
            static uint8_t last[16]; static int nn = -1; static uint32_t pa[16];
            if (nn < 0) { nn = 0; const char *q = getenv("PEEK"); while (*q && nn < 16) { pa[nn++] = (uint32_t)strtoul(q, (char **)&q, 16); if (*q == ',') q++; } memset(last, 0xEE, sizeof last); }
            for (int i = 0; i < nn; i++) if (s->mem[pa[i]] != last[i]) { last[i] = s->mem[pa[i]]; printf("f%d %05X=%02X\n", fr, pa[i], last[i]); }
        }
        if (every && fr % every == 0) printf("f%d interp %lu compiles %d native %d dirty %lu\n", fr, s->interp_steps, s->compiles, s->native_ok, s->cpu.dirty_count);
        if (every && fr % every == 0) {
            long nz = 0;
            for (int q = 0; q < 4; q++) for (int i = 0; i < 65536; i++) nz += s->vga.plane[q][i] != 0;
            int dac = 0;
            for (int i = 0; i < 256; i++) dac += s->vga.dac[i][0] + s->vga.dac[i][1] + s->vga.dac[i][2];
            printf("f%d %04X:%04X mode %02X planes %ld dac %d start %02X%02X map %X gc5 %02X attr10 %02X\n", fr, s->cpu.sreg[CS], s->cpu.ip, s->mode,
                   nz, dac, s->vga.crtc[12], s->vga.crtc[13], s->vga.seq[2], s->vga.gc[5], s->vga.attr[0x10]);
        }
        char key[16];
        snprintf(key, sizeof key, "%d", fr);
        if (getenv("DUMPAT")) {
            const char *q = getenv("DUMPAT");
            while ((q = strstr(q, key))) {
                if ((q == getenv("DUMPAT") || q[-1] == ',') && (q[strlen(key)] == ',' || !q[strlen(key)])) {
                    char path[512];
                    snprintf(path, sizeof path, "%s/m%05d.bin", argv[4], fr);
                    FILE *m = fopen(path, "wb");
                    fwrite(s->mem, 1, 0xA0000, m);
                    fclose(m);
                    printf("dump f%d CS:IP %04X:%04X SS:SP %04X:%04X\n", fr, s->cpu.sreg[CS], s->cpu.ip, s->cpu.sreg[SS], s->cpu.r[SP]);
                    break;
                }
                q++;
            }
        }
        const char *p = shots;
        while ((p = strstr(p, key))) {
            if ((p == shots || p[-1] == ',') && (p[strlen(key)] == ',' || !p[strlen(key)])) {
                char path[512];
                snprintf(path, sizeof path, "%s/f%05d.ppm", argv[4], fr);
                ppm(path, px);
                break;
            }
            p++;
        }
    }
    if (getenv("MEMOUT")) { FILE *m = fopen(getenv("MEMOUT"), "wb"); fwrite(s->mem, 1, 1 << 20, m); fclose(m); }
    printf("pic irr %02X isr %02X imr %02X IF %d pit0 reload %u mode %d next_irq0-cyc %ld halted %d\n", s->irr, s->isr, s->imr,
           !!(s->cpu.flags & 0x200), s->pit_reload[0], s->pit_mode[0], (long)(s->next_irq0 - s->cpu.cyc), s->cpu.halted);
    { uint32_t sp = ((uint32_t)s->cpu.sreg[SS] << 4) + s->cpu.r[SP]; printf("stack:"); for (int i = 0; i < 12; i++) printf(" %04X", s->mem[sp + 2 * i] | s->mem[sp + 2 * i + 1] << 8); printf("\n"); }
    printf("audio rms %.0f over %ld samples\n", nsamp ? __builtin_sqrt(sq / nsamp) : 0.0, nsamp);
    printf("end: exited %d at %04X:%04X, mode %02X, interp steps %lu\n", s->exited, s->cpu.sreg[CS], s->cpu.ip, s->mode, s->interp_steps);
    { long nz = 0; for (int i = 0xA0000; i < 0xC0000; i++) nz += s->mem[i] != 0; printf("A0000-BFFFF nonzero %ld, vga_on %d\n", nz, s->cpu.vga_on); }
    printf("vga writes %lu\nports in:", vwrites);
    for (int i = 0; i < 0x400; i++) if (pin[i]) printf(" %X:%lu", i, pin[i]);
    printf("\nports out:");
    for (int i = 0; i < 0x400; i++) if (pout[i]) printf(" %X:%lu", i, pout[i]);
    printf("\n");
    printf("int 21h:");
    for (int i = 0; i < 256; i++) if (s->stat21[i]) printf(" %02X:%lu", i, s->stat21[i]);
    printf("\nint 10h/16h:");
    for (int i = 0; i < 256; i++) if (s->stat16[i]) printf(" %02X:%lu", i, s->stat16[i]);
    printf("\n");
    return 0;
}
