// Atari 7800-compatible console for PocketGen: 6502 ("Sally"), the MARIA
// display-list graphics chip, TIA sound and inputs, RIOT switches and timer.
// NTSC timing: 263 lines of 113.5 CPU cycles (1.79 MHz). Unbanked
// cartridges up to 48 KB. The CPU runs as recompiled native code built on the
// device from the user's own cartridge; the interpreter covers anything else.
// Written for PocketGen from public hardware documentation (the 7800
// Software Guide and the MARIA notes collected by the homebrew community).
#ifndef PG_A78_H
#define PG_A78_H

#include <stdint.h>

#include "../m6502/m6502.h"
#include "../recomp/native.h"

#define A78_W 320
#define A78_H 224
#define A78_AUDIO_RATE 48000
#define A78_MAX_SAMPLES 1024

// Input bits
enum {
    A78_UP = 1, A78_DOWN = 2, A78_LEFT = 4, A78_RIGHT = 8,
    A78_B1 = 16, A78_B2 = 32, A78_SELECT = 64, A78_RESET = 128, A78_PAUSE = 256,
};

typedef struct a78 {
    uint8_t *rom;
    int rom_size;
    uint16_t rom_base;      // first address the cartridge occupies

    uint8_t ram[0x1000];    // $1800-$27FF
    uint8_t riot_ram[0x80];
    uint8_t maria[0x20];    // $20-$3F as written
    uint8_t tia_in[0x10];

    // MARIA state
    uint16_t dpp;           // current DLL entry
    int zone_offset;
    int h8, h16;
    int wmode;
    uint8_t line_ram[160];
    int dma_active;         // DLL fetched this frame
    uint32_t frame[A78_W * A78_H];

    // RIOT
    uint8_t swcha_out, swacnt, swchb_out, swbcnt;
    unsigned long timer_start;
    int timer_shift;
    uint8_t timer_value;
    int timer_irq_seen;

    // TIA sound
    uint8_t audc[2], audf[2], audv[2];
    int div_cnt[2], div_max[2];
    int p4[2], p5[2], p9[2];
    int outvol[2];
    unsigned long snd_next_tick;
    double sample_clock;
    int32_t acc;
    int acc_n;
    float dc_prev_in, dc_prev_out;
    int16_t samples[A78_MAX_SAMPLES];
    int sample_count;

    uint16_t inputs;
    int slow_half;          // TIA/RIOT accesses run at 2/3 speed
    unsigned long line_end; // cycle at which the current line ends (WSYNC target)
    int line;

    m6502 cpu;
    unsigned long frames;
    unsigned long next_line_start;

    pg_native native;
    int native_ok;
    int translated;
    unsigned long interp_steps;
    uint8_t *missed;        // 64K-bit bitmap of code addresses run by the interpreter
    char status_text[1200];
} a78;

// Takes a .a78 file (with or without the 128-byte header) or a raw image.
a78 *a78_create(const uint8_t *image, int size, const char **error);
void a78_destroy(a78 *s);
void a78_reset(a78 *s);
int a78_recompile(a78 *s, const uint32_t *extra, int extra_count);
void a78_set_inputs(a78 *s, uint16_t bits);
// Runs one frame. pixels: A78_W*A78_H ARGB. Returns the number of samples.
int a78_run_frame(a78 *s, uint32_t *pixels, int16_t *audio);
int a78_take_missed(a78 *s, uint32_t *out, int max);
// RAM as the game sees it, without side effects (for tap-to-pick menus).
uint8_t a78_peek(a78 *s, uint32_t a);
#endif
