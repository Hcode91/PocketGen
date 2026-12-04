// WWF Superstars (Technos Japan, 1989) board.
//
// Hardware layout follows MAME's wwfsstar.cpp (BSD-3-Clause, David Haywood,
// Stephane Humbert): 68000 at 10 MHz, Z80 at 3.58 MHz for sound with a YM2151
// and an OKI MSM6295, a 16x16 background layer with scrolling, 16x16 sprites
// and an 8x8 text layer. Scanline interrupts: level 5 every 16 lines, level 6
// at vblank. Both CPUs run as native code recompiled on the device from the
// user's ROMs; the interpreters cover anything else.
#ifndef PG_WWFSSTAR_H
#define PG_WWFSSTAR_H

#include <stdint.h>

#include "../m68k/m68k.h"
#include "../recomp/native.h"
#include "../z80/z80.h"
#include "okim6295.h"
#include "ym2151.h"

#define WWF_W 256
#define WWF_H 240
#define WWF_AUDIO_RATE 48000
#define WWF_MAX_SAMPLES 1024

// Input bits (active high here; the board inverts them).
enum {
    WWF_UP = 1 << 0, WWF_DOWN = 1 << 1, WWF_LEFT = 1 << 2, WWF_RIGHT = 1 << 3,
    WWF_B1 = 1 << 4, WWF_B2 = 1 << 5,
    WWF_START_A = 1 << 6,  // 1P vs CPU
    WWF_START_B = 1 << 7,  // 1P vs 2P
    WWF_START_C = 1 << 8,  // 1P/2P vs CPU (tag)
    WWF_COIN = 1 << 9, WWF_SERVICE = 1 << 10,
};

typedef struct wwfsstar {
    // ROM regions as in MAME's ROM_START(wwfsstar)
    uint8_t *maincpu;   // 0x40000, big-endian words
    uint8_t *audiocpu;  // 0x8000
    uint8_t *oki_rom;   // 0x40000
    uint8_t *fgtiles;   // 0x20000
    uint8_t *sprites;   // 0x200000
    uint8_t *bgtiles;   // 0x80000

    // decoded graphics, one byte per pixel
    uint8_t *fg_gfx;    // 4096 x 8x8
    uint8_t *spr_gfx;   // 16384 x 16x16
    uint8_t *bg_gfx;    // 4096 x 16x16

    uint8_t fg_ram[0x1000], bg_ram[0x1000], spr_ram[0x400], pal_ram[0x300], work_ram[0x4000];
    uint8_t z80_ram[0x800];
    uint16_t scroll[2];
    int flip, vblank, irq5, irq6;
    uint8_t soundlatch;
    uint32_t inputs;
    uint8_t dsw1, dsw2;

    m68k cpu;
    z80 snd;
    unsigned long frames;
    unsigned long z80_base;   // Z80 cycle count at frame start

    // video: pens for the whole screen, rendered in bands as the frame runs
    uint16_t pens[WWF_H * WWF_W];
    int rendered_to;          // next screen line (bitmap coordinates) to draw

    // sound
    pg_ym2151 *ym;
    pg_okim6295 oki;
    double ym_next, oki_next, out_next;
    unsigned long ym_last_clock;
    int32_t ym_prev, ym_cur;
    int oki_cur;
    int16_t samples[WWF_MAX_SAMPLES];
    int sample_count;
    float dc_in, dc_out;

    // recompiled code
    pg_native native, snd_native;
    int native_ok, snd_native_ok;
    int translated, snd_translated;
    unsigned long interp_steps, snd_interp_steps;
    uint8_t missed[0x40000 / 16];     // 68000: one bit per word address in ROM
    uint8_t snd_missed[0x8000 / 8];   // Z80
    char status[1200];
} wwfsstar;

// Regions are allocated here; the caller fills them before wwfsstar_reset.
wwfsstar *wwfsstar_create(void);
void wwfsstar_destroy(wwfsstar *w);
void wwfsstar_reset(wwfsstar *w);
// Learned entries: 68000 addresses, and Z80 addresses with bit 24 set.
int wwfsstar_recompile(wwfsstar *w, const uint32_t *extra, int extra_count, int check_each_insn);
void wwfsstar_set_inputs(wwfsstar *w, uint32_t bits);
// Runs one frame (57.4 Hz). Returns the number of 48 kHz samples written.
int wwfsstar_run_frame(wwfsstar *w, uint32_t *pixels, int16_t *audio);
int wwfsstar_take_missed(wwfsstar *w, uint32_t *out, int max);
// RAM as the game sees it, without side effects (for tap-to-pick menus).
uint8_t wwfsstar_peek(wwfsstar *w, uint32_t a);
#endif
