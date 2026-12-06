// Probe: plays a game headless on one board for reverse-engineering menus
// and checking tap-to-pick definitions. Interpreter only.
//   probe <game file or folder> <frames> <outdir>
// Environment:
//   SCRIPT=file  lines "frame keys" (keys in hex, held from that frame on)
//   TAPS=file    lines "frame x y" (game pixels): taps through tap-to-pick
//   PEEK=a,b     hex addresses to print whenever they change
//   KEYLOG=1     print the keys the tap menus press
//   MENUS=id     content id whose menus to use (prints the active menu as it changes)
//   SHOTS=a,b,c  frames to save as PPM (or "every:N")
//   DUMP=file    RAM (DUMP_LO..DUMP_HI) of every frame, appended raw
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/touch/tapmenu.h"

#if defined(B_NES)
#include "../../app/src/main/cpp/board/nes.h"
typedef nes board; enum { W = NES_W, H = NES_H, MAXS = NES_MAX_SAMPLES };
static uint32_t LO = 0, HI = 0x800;
static board *open_game(uint8_t *d, int n) { const char *e; board *b = nes_create(d, n, &e); if (b) nes_reset(b); else puts(e); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { nes_set_pad(b, (uint8_t)in); return nes_run_frame(b, px, au); }
static uint8_t peek(void *b, uint32_t a) { return nes_peek((board *)b, a); }
#elif defined(B_SMS)
#include "../../app/src/main/cpp/board/sms.h"
typedef sms board; enum { W = SMS_W, H = SMS_H, MAXS = SMS_MAX_SAMPLES };
static uint32_t LO = 0xC000, HI = 0x10000;
static board *open_game(uint8_t *d, int n) { const char *e; board *b = sms_create(d, n, &e); if (b) sms_reset(b); else puts(e); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { sms_set_inputs(b, (uint8_t)in); return sms_run_frame(b, px, au); }
static uint8_t peek(void *b, uint32_t a) { return sms_peek((board *)b, a); }
#elif defined(B_A78)
#include "../../app/src/main/cpp/board/a78.h"
typedef a78 board; enum { W = A78_W, H = A78_H, MAXS = A78_MAX_SAMPLES };
static uint32_t LO = 0x1800, HI = 0x2800;
static board *open_game(uint8_t *d, int n) { const char *e; board *b = a78_create(d, n, &e); if (b) a78_reset(b); else puts(e); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { a78_set_inputs(b, (uint16_t)in); return a78_run_frame(b, px, au); }
static uint8_t peek(void *b, uint32_t a) { return a78_peek((board *)b, a); }
#elif defined(B_PCE)
#include "../../app/src/main/cpp/board/pce.h"
typedef pce board; enum { W = PCE_W, H = PCE_H, MAXS = PCE_MAX_SAMPLES };
static uint32_t LO = 0, HI = 0x2000;
static board *open_game(uint8_t *d, int n) { const char *e; board *b = pce_create(d, (uint32_t)n, &e); if (b) pce_reset(b); else puts(e); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { pce_set_inputs(b, in); return pce_run_frame(b, px, au); }
static uint8_t peek(void *b, uint32_t a) { return pce_peek((board *)b, a); }
#elif defined(B_C64)
#include "../../app/src/main/cpp/board/c64.h"
typedef c64 board; enum { W = C64_W, H = C64_H, MAXS = C64_MAX_SAMPLES };
static uint32_t LO = 0, HI = 0x10000;
static board *open_game(uint8_t *d, int n) { const char *e; board *b = c64_create(d, (uint32_t)n, &e); if (b) c64_reset(b); else puts(e); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { c64_set_inputs(b, in); return c64_run_frame(b, px, au); }
static uint8_t peek(void *b, uint32_t a) { return c64_peek((board *)b, a); }
#elif defined(B_WWF)
#include "../../app/src/main/cpp/board/wwfsstar.h"
typedef wwfsstar board; enum { W = WWF_W, H = WWF_H, MAXS = WWF_MAX_SAMPLES };
static uint32_t LO = 0x1C0000, HI = 0x1C4000;
board *wwf_load(const char *dir);  // wwf_load.c
static board *open_game(uint8_t *d, int n) { (void)n; board *b = wwf_load((const char *)d); if (b) wwfsstar_reset(b); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { wwfsstar_set_inputs(b, in); return wwfsstar_run_frame(b, px, au); }
static uint8_t peek(void *b, uint32_t a) { return wwfsstar_peek((board *)b, a); }
#elif defined(B_WF)
#include "../../app/src/main/cpp/board/wwfwfest.h"
typedef wwfwfest board; enum { W = WF_W, H = WF_H, MAXS = WF_MAX_SAMPLES };
static uint32_t LO = 0x1C0000, HI = 0x1C4000;
board *wf_load(const char *dir);  // ../wwfwfest/load.c
static board *open_game(uint8_t *d, int n) { (void)n; board *b = wf_load((const char *)d); if (b) wwfwfest_reset(b); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { wwfwfest_set_inputs(b, in); return wwfwfest_run_frame(b, px, au); }
static uint8_t peek(void *b, uint32_t a) { return wwfwfest_peek((board *)b, a); }
#elif defined(B_MD)
#include "../../app/src/main/cpp/board/md.h"
typedef md board; enum { W = MD_W, H = MD_H, MAXS = MD_MAX_SAMPLES };
static uint32_t LO = 0xFF0000, HI = 0x1000000;
static board *open_game(uint8_t *d, int n) { const char *e; board *b = md_create(d, n, &e); if (b) md_reset(b); else puts(e); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { md_set_pads(b, in, 0); return md_run_frame(b, px, au); }
static uint8_t peek(void *b, uint32_t a) { return md_peek((board *)b, a); }
#elif defined(B_GB)
#include "../../app/src/main/cpp/board/gb.h"
typedef gb board; enum { W = GB_W, H = GB_H, MAXS = GB_MAX_SAMPLES };
static uint32_t LO = 0xC000, HI = 0x10000;
static board *open_game(uint8_t *d, int n) { const char *e; board *b = gb_create(d, n, &e); if (b) gb_reset(b); else puts(e); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { gb_set_inputs(b, in); return gb_run_frame(b, px, au); }
static uint8_t peek(void *b, uint32_t a) { return gb_peek((board *)b, a); }
#elif defined(B_APP)
#include "../../app/src/main/cpp/board/appoooh.h"
typedef appoooh board; enum { W = APPOOOH_W, H = APPOOOH_H, MAXS = APPOOOH_SAMPLES_PER_FRAME };
static uint32_t LO = 0xE000, HI = 0x10000;
board *app_load(const char *dir);  // app_load.c
static board *open_game(uint8_t *d, int n) { (void)n; board *b = app_load((const char *)d); if (b) appoooh_reset(b); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { appoooh_set_inputs(b, in); appoooh_run_frame(b, px, au); return APPOOOH_SAMPLES_PER_FRAME; }
static uint8_t peek(void *b, uint32_t a) { return appoooh_peek((board *)b, a); }
#elif defined(B_SNES)
#include "../../app/src/main/cpp/board/snes.h"
typedef snes board; enum { W = SNES_W, H = SNES_H, MAXS = SNES_MAX_SAMPLES };
static uint32_t LO = 0x7E0000, HI = 0x800000;
static board *open_game(uint8_t *d, int n) { const char *e; board *b = snes_create(d, n, &e); if (b) snes_reset(b); else puts(e); return b; }
static int frame(board *b, uint32_t in, uint32_t *px, int16_t *au) { snes_set_inputs(b, in); return snes_run_frame(b, px, au); }
static uint8_t peek(void *b, uint32_t a) { return snes_peek((board *)b, a); }
#endif

typedef struct { int f; uint32_t keys; } step;
typedef struct { int f, x, y; } tap;

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    static uint8_t img[1 << 23];
    int n = 0;
#if defined(B_WWF) || defined(B_WF) || defined(B_APP)
    snprintf((char *)img, sizeof img, "%s", argv[1]);
#else
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    n = (int)fread(img, 1, sizeof img, f);
    fclose(f);
#endif
    board *b = open_game(img, n);
    if (!b) return 1;
    int frames = atoi(argv[2]);
    static step steps[4096]; int ns = 0;
    static tap taps[1024]; int nt = 0;
    if (getenv("SCRIPT")) {
        FILE *s = fopen(getenv("SCRIPT"), "r");
        while (s && ns < 4096 && fscanf(s, "%d %x", &steps[ns].f, &steps[ns].keys) == 2) ns++;
        if (s) fclose(s);
    }
    if (getenv("TAPS")) {
        FILE *s = fopen(getenv("TAPS"), "r");
        while (s && nt < 1024 && fscanf(s, "%d %d %d", &taps[nt].f, &taps[nt].x, &taps[nt].y) == 3) nt++;
        if (s) fclose(s);
    }
    if (getenv("MENUS") && !tm_attach(b, getenv("MENUS"), peek)) printf("no menus for %s\n", getenv("MENUS"));
    const char *shots = getenv("SHOTS");
    int every = shots && !strncmp(shots, "every:", 6) ? atoi(shots + 6) : 0;
    if (getenv("DUMP_LO")) LO = (uint32_t)strtoul(getenv("DUMP_LO"), NULL, 16);
    if (getenv("DUMP_HI")) HI = (uint32_t)strtoul(getenv("DUMP_HI"), NULL, 16);
    FILE *dump = getenv("DUMP") ? fopen(getenv("DUMP"), "wb") : NULL;
    static uint32_t px[W * H];
    static int16_t au[MAXS * 2];
    uint32_t keys = 0;
    const char *last = NULL;
    for (int fr = 0; fr < frames; fr++) {
        for (int i = 0; i < ns; i++) if (steps[i].f == fr) keys = steps[i].keys;
        for (int i = 0; i < nt; i++) if (taps[i].f == fr) { tm_tap(b, taps[i].x, taps[i].y); printf("f%d tap %d,%d\n", fr, taps[i].x, taps[i].y); }
        uint32_t extra = tm_frame(b);
        static uint32_t last_extra;
        static int npk = -1; static uint32_t pk[16]; static int pkv[16];
        if (npk < 0) {
            npk = 0;
            for (char *q = getenv("PEEK"); q && *q && npk < 16; ) { pk[npk] = (uint32_t)strtoul(q, &q, 16); pkv[npk++] = -1; if (*q == ',') q++; }
        }
        for (int i = 0; i < npk; i++) {
            int v = peek(b, pk[i]);
            if (v != pkv[i]) { printf("f%d %x=%02x\n", fr, pk[i], v); pkv[i] = v; }
        }
        if (getenv("KEYLOG") && extra != last_extra) printf("f%d keys %x\n", fr, extra);
        last_extra = extra;
        const char *act = tm_active(b);
        if (act != last) { printf("f%d menu %s\n", fr, act ? act : "-"); last = act; }
        frame(b, keys | extra, px, au);
#if defined(B_SNES)
        if (getenv("PCLOG") && fr >= atoi(getenv("PCLOG"))) printf("f%d pc %02X:%04X setini %02X mode %02X\n", fr, b->cpu.pbr, b->cpu.pc, b->ppu.setini, b->ppu.bgmode);
#endif
        if (dump) for (uint32_t a = LO; a < HI; a++) fputc(peek(b, a), dump);
        int save = every ? (fr + 1) % every == 0 : 0;
        if (shots && !every) {
            char key[16]; snprintf(key, sizeof key, "%d", fr + 1);
            const char *p = shots;
            while (p && *p) { if (!strncmp(p, key, strlen(key)) && (p[strlen(key)] == ',' || !p[strlen(key)])) save = 1; p = strchr(p, ','); if (p) p++; }
        }
        if (save) {
            char path[512]; snprintf(path, sizeof path, "%s/f%05d.ppm", argv[3], fr + 1);
            FILE *o = fopen(path, "wb");
            fprintf(o, "P6 %d %d 255\n", W, H);
            for (int i = 0; i < W * H; i++) { uint8_t c[3] = {(uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8), (uint8_t)px[i]}; fwrite(c, 1, 3, o); }
            fclose(o);
        }
    }
    if (dump) fclose(dump);
    return 0;
}
