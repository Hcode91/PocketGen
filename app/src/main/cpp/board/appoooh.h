// Appoooh (Sanritsu / Sega, 1984) board.
//
// Hardware layout follows MAME's appoooh.cpp (BSD-3-Clause, Tatsuyuki Satoh):
// Z80 at 3.072 MHz, two 32x32 tilemaps, two 8-sprite banks, three SN76489A,
// one MSM5205, NMI on vblank. The CPU runs as recompiled native code built on
// the device from the user's ROM; the interpreter covers anything else.
#ifndef PG_APPOOOH_H
#define PG_APPOOOH_H

#include <stdint.h>

#include "../recomp/z80native.h"
#include "msm5205.h"
#include "sn76489.h"

#define APPOOOH_W 256
#define APPOOOH_H 224
#define APPOOOH_AUDIO_RATE 48000
#define APPOOOH_SAMPLES_PER_FRAME 800

// Input bits (active high).
enum {
    APP_UP = 1 << 0, APP_RIGHT = 1 << 1, APP_DOWN = 1 << 2, APP_LEFT = 1 << 3,
    APP_B1 = 1 << 4, APP_B2 = 1 << 5, APP_B3 = 1 << 6,
    APP_COIN = 1 << 7, APP_START1 = 1 << 8, APP_START2 = 1 << 9, APP_SERVICE = 1 << 10,
};

typedef struct {
    uint32_t cyc;
    uint8_t kind;  // 0..2 SN chip, 3 ADPCM start
    uint8_t data;
} appoooh_event;

typedef struct appoooh {
    // ROM regions, laid out as in MAME's ROM_START(appoooh)
    uint8_t cpu[0x14000];
    uint8_t gfx1[0xC000];
    uint8_t gfx2[0xC000];
    uint8_t proms[0x220];
    uint8_t adpcm[0x10000];

    uint8_t ram[0x2000];  // E000-FFFF (work RAM, sprite/video/colour RAM)

    // decoded graphics: one byte per pixel
    uint8_t chars[2][2048 * 64];
    uint8_t sprites[2][512 * 256];
    uint32_t palette[512];  // ARGB

    int bank, nmi_mask, flip, priority, scroll_x;
    uint32_t inputs;
    uint8_t dsw;

    z80 cpu_state;
    unsigned long frame_start;   // cycle count where the current frame began
    unsigned long frame_end;     // and where it ends (a fixed 51200-cycle grid)

    // sound
    pg_sn76489 sn[3];
    pg_msm5205 msm;
    uint32_t adpcm_address;
    int adpcm_playing;
    int msm_phase;
    float dc_prev_in, dc_prev_out;
    appoooh_event events[4096];
    int event_count;

    // recompiled code
    pg_z80_native native;
    int native_ok;
    int translated;            // instructions in the generated code
    unsigned long interp_steps;
    unsigned long frames;
    uint8_t *missed;           // bitmap of ROM entry keys reached only by the interpreter
    int missed_new;
    char status[1200];
} appoooh;

// Regions must already be laid out; returns NULL on allocation failure.
appoooh *appoooh_create(void);
void appoooh_destroy(appoooh *a);
void appoooh_reset(appoooh *a);

// Builds the native code. extra_entries are keys from earlier sessions
// (see appoooh_take_missed). Returns 1 when native code is in use, 0 when the
// board falls back to the interpreter (a->status says why).
int appoooh_recompile(appoooh *a, const uint32_t *extra_entries, int extra_count, int check_each_insn);

void appoooh_set_inputs(appoooh *a, uint32_t bits);
// Runs one 60 Hz frame. pixels: APPOOOH_W*APPOOOH_H ARGB; audio: 800 mono samples.
void appoooh_run_frame(appoooh *a, uint32_t *pixels, int16_t *audio);

// Entry points the interpreter had to handle since the last call; the caller
// stores them and passes them back to appoooh_recompile next time.
int appoooh_take_missed(appoooh *a, uint32_t *out, int max);
// RAM as the game sees it, without side effects (for tap-to-pick menus).
uint8_t appoooh_peek(appoooh *s, uint32_t a);
#endif
