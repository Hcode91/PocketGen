// Nintendo Game Boy (DMG) board.
//
// Written from the Pan Docs: SM83 CPU (recompiled on the device from the
// user's cartridge; RAM code and the rest on the interpreter), the LCD
// controller rendered a line at a time with its mode timing and STAT
// interrupts, timer, joypad, the four-channel APU, OAM DMA, and MBC1, MBC3
// (without the clock) and MBC5 cartridges.
#ifndef PG_GB_H
#define PG_GB_H

#include <stdint.h>

#include "../recomp/native.h"
#include "../sm83/sm83.h"

#define GB_W 160
#define GB_H 144
#define GB_AUDIO_RATE 48000
#define GB_MAX_SAMPLES 1024

enum {
    GB_RIGHT = 1 << 0, GB_LEFT = 1 << 1, GB_UP = 1 << 2, GB_DOWN = 1 << 3,
    GB_A = 1 << 4, GB_B = 1 << 5, GB_SELECT = 1 << 6, GB_START = 1 << 7,
};

typedef struct {
    // square 1/2, wave, noise
    int on, dac;
    int length, length_on;
    int vol, env_dir, env_period, env_timer;
    int freq, timer, pos, duty;
    int sweep_period, sweep_dir, sweep_shift, sweep_timer, sweep_on, shadow;
    uint16_t lfsr;
    int out;
} gb_chan;

typedef struct gb {
    uint8_t *rom;
    uint32_t rom_size, rom_banks;
    uint8_t *eram;
    uint32_t eram_size;
    int mbc;                   // 0 none, 1, 3, 5
    int ram_on, mbc1_mode;
    uint32_t bank_lo, bank_hi, ram_bank;

    uint8_t vram[0x2000], wram[0x2000], oam[0xA0], hram[0x7F], io[0x80];

    sm83 cpu;
    unsigned long frames;
    uint32_t inputs;

    // timer
    uint16_t div;              // internal 16-bit divider
    unsigned long timer_at;    // cycle the timer was brought up to

    // LCD
    int ly, mode, window_line, stat_line;
    unsigned long ppu_next;    // cycle of the next mode change
    uint8_t shade[GB_W * GB_H];
    uint8_t line_bg[GB_W];

    // serial
    unsigned long serial_done;

    // sound
    gb_chan ch[4];
    uint8_t wave[16];
    int apu_on, seq_step;
    unsigned long apu_at;      // cycle the APU was brought up to
    double out_next;
    unsigned long seq_next;
    int16_t samples[GB_MAX_SAMPLES];
    int sample_count;
    float dc_in, dc_out, acc;
    int acc_n;

    // recompiled code
    pg_native native;
    int native_ok;
    int translated;
    unsigned long interp_steps;
    uint8_t *missed;           // one bit per ROM byte
    char status[1200];
} gb;

gb *gb_create(const uint8_t *image, int size, const char **error);
void gb_destroy(gb *g);
void gb_reset(gb *g);
// Learned entries: bank << 16 | address.
int gb_recompile(gb *g, const uint32_t *extra, int extra_count, int check_each_insn);
void gb_set_inputs(gb *g, uint32_t bits);
// Runs one frame (59.73 Hz). Returns the number of 48 kHz samples written.
int gb_run_frame(gb *g, uint32_t *pixels, int16_t *audio);
int gb_take_missed(gb *g, uint32_t *out, int max);
// Work RAM and high RAM as the game sees them, without side effects (tap menus).
uint8_t gb_peek(gb *g, uint32_t a);
#endif
