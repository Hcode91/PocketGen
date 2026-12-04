// Sega Master System for PocketGen: Sega mapper cartridges, mode 4 VDP,
// SN76489 PSG, two pads. NTSC timing (262 lines of 228 CPU cycles).
// The Z80 runs as recompiled native code built on the device from the user's
// own cartridge; the interpreter covers anything else.
// Written for PocketGen from the SMS Power! hardware documentation.
#ifndef PG_SMS_H
#define PG_SMS_H

#include <stdint.h>

#include "../recomp/z80native.h"
#include "sn76489.h"

#define SMS_W 256
#define SMS_H 192
#define SMS_AUDIO_RATE 48000
#define SMS_MAX_SAMPLES 1024

// Input bits
enum {
    SMS_UP = 1, SMS_DOWN = 2, SMS_LEFT = 4, SMS_RIGHT = 8,
    SMS_B1 = 16, SMS_B2 = 32, SMS_PAUSE = 64, SMS_RESET = 128,
};

typedef struct sms {
    // cartridge
    uint8_t *rom;
    int rom_size;
    int banks;            // 16 KB banks
    uint8_t mapper[4];    // $FFFC control, $FFFD-$FFFF slot banks
    uint8_t cart_ram[0x8000];
    int slots_moved;      // slot 0/1 left their reset banks (native code assumes they don't)

    uint8_t ram[0x2000];

    // VDP
    uint8_t vram[0x4000];
    uint8_t cram[32];
    uint8_t reg[16];
    uint16_t addr;
    uint8_t code, latch, read_buf;
    uint8_t status;
    uint8_t line_flag;
    uint8_t line_counter;
    uint8_t vscroll_latch;
    int line;
    uint32_t frame[SMS_W * SMS_H];

    // I/O
    uint8_t io_ctrl;
    uint8_t inputs, prev_inputs;

    // sound
    pg_sn76489 psg;
    unsigned long psg_next_tick;
    double sample_clock;      // CPU cycle of the next output sample
    int32_t acc;
    int acc_n;
    float dc_prev_in, dc_prev_out;
    int16_t samples[SMS_MAX_SAMPLES];
    int sample_count;

    z80 cpu;
    unsigned long frame_start;
    unsigned long frames;

    // recompiled code
    pg_z80_native native;
    int native_ok;
    int translated;
    unsigned long interp_steps;
    uint8_t *missed;    // bitmap over recompiler keys reached only by the interpreter
    char status_text[1200];
} sms;

// Takes a raw .sms image (an optional 512-byte copier header is skipped).
sms *sms_create(const uint8_t *image, int size, const char **error);
void sms_destroy(sms *s);
void sms_reset(sms *s);
int sms_recompile(sms *s, const uint32_t *extra, int extra_count);
void sms_set_inputs(sms *s, uint8_t bits);
// Runs one frame. pixels: SMS_W*SMS_H ARGB. Returns the number of audio
// samples written to audio (about 800).
int sms_run_frame(sms *s, uint32_t *pixels, int16_t *audio);
int sms_take_missed(sms *s, uint32_t *out, int max);
// RAM as the game sees it, without side effects (for tap-to-pick menus).
uint8_t sms_peek(sms *s, uint32_t a);
#endif
