// WWF WrestleFest (Technos Japan, 1991) board.
//
// Hardware layout follows MAME's ddragon3.cpp (BSD-3-Clause, Bryan McPhail,
// David Haywood): 68000 at 12 MHz, Z80 at 3.58 MHz for sound with a YM2151
// and a banked OKI MSM6295, two 16x16 scrolling layers, buffered 16x16
// sprites, an 8x8 text layer and 8192 colours. Scanline interrupts: level 2
// every 16 lines, level 3 at vblank (line 248). Both CPUs run as native code
// recompiled on the device from the user's ROMs.
#ifndef PG_WWFWFEST_H
#define PG_WWFWFEST_H

#include <stdint.h>

#include "../m68k/m68k.h"
#include "../recomp/native.h"
#include "../z80/z80.h"
#include "okim6295.h"
#include "ym2151.h"

#define WF_W 320
#define WF_H 240
#define WF_AUDIO_RATE 48000
#define WF_MAX_SAMPLES 1024

// Input bits (active high here; the board inverts them). Player 1 only.
enum {
    WF_UP = 1 << 0, WF_DOWN = 1 << 1, WF_LEFT = 1 << 2, WF_RIGHT = 1 << 3,
    WF_B1 = 1 << 4, WF_B2 = 1 << 5,  // punch, kick
    WF_START = 1 << 6,
    WF_COIN = 1 << 9, WF_SERVICE = 1 << 10,
};

typedef struct wwfwfest {
    // ROM regions as in MAME's ROM_START(wwfwfest)
    uint8_t *maincpu;   // 0x80000, big-endian words
    uint8_t *audiocpu;  // 0x10000
    uint8_t *oki_rom;   // 0x80000, two banks
    uint8_t *gfx1;      // 0x20000 text tiles
    uint8_t *gfx2;      // 0x800000 sprites
    uint8_t *gfx3;      // 0x80000 background tiles

    // decoded graphics, one byte per pixel
    uint8_t *txt_gfx;   // 4096 x 8x8
    uint8_t *spr_gfx;   // 32768 x 16x16
    uint8_t *bg_gfx;    // 4096 x 16x16

    uint8_t fg0_ram[0x1000];          // text layer, one byte per word
    uint16_t fg_ram[0x800], bg_ram[0x800];
    uint8_t spr_ram[0x2000], spr_buf[0x2000];
    uint16_t pal_ram[0x2000];
    uint8_t work_ram[0x4000];
    uint8_t z80_ram[0x800];
    uint16_t fg_scrollx, fg_scrolly, bg_scrollx, bg_scrolly, bg_tilebase;
    uint8_t pri;
    int flip, vblank, irq2, irq3;
    uint8_t soundlatch;
    uint32_t inputs;
    uint8_t dsw1, dsw2;

    m68k cpu;
    z80 snd;
    unsigned long frames;

    uint16_t pens[WF_H * WF_W];
    int rendered_to;

    pg_ym2151 *ym;
    pg_okim6295 oki;
    double ym_next, oki_next, out_next;
    unsigned long ym_last_clock;
    int32_t ym_prev, ym_cur;
    int oki_cur;
    int16_t samples[WF_MAX_SAMPLES];
    int sample_count;
    float dc_in, dc_out;

    pg_native native, snd_native;
    int native_ok, snd_native_ok;
    int translated, snd_translated;
    unsigned long interp_steps, snd_interp_steps;
    uint8_t missed[0x80000 / 16];     // 68000: one bit per word address in ROM
    uint8_t snd_missed[0xC000 / 8];   // Z80
    char status[1200];
} wwfwfest;

// Regions are allocated here; the caller fills them before wwfwfest_reset.
wwfwfest *wwfwfest_create(void);
void wwfwfest_destroy(wwfwfest *w);
void wwfwfest_reset(wwfwfest *w);
// Learned entries: 68000 addresses, and Z80 addresses with bit 24 set.
int wwfwfest_recompile(wwfwfest *w, const uint32_t *extra, int extra_count, int check_each_insn);
void wwfwfest_set_inputs(wwfwfest *w, uint32_t bits);
// Runs one frame (57.4 Hz). Returns the number of 48 kHz samples written.
int wwfwfest_run_frame(wwfwfest *w, uint32_t *pixels, int16_t *audio);
int wwfwfest_take_missed(wwfwfest *w, uint32_t *out, int max);
// Work RAM as the game sees it, without side effects (for tap-to-pick menus).
uint8_t wwfwfest_peek(wwfwfest *w, uint32_t a);
#endif
