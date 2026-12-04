// PC Engine (HuCard) board.
//
// The HuC6270 video display controller and HuC6260 colour encoder follow
// MAME's huc6270.cpp / huc6260.cpp (BSD-3-Clause, Wilbert Pol), stepped one
// master clock at a time; the PSG follows MAME's c6280.cpp (BSD-3-Clause,
// Charles MacDonald). The HuC6280 runs as native code recompiled on the
// device from the user's HuCard image; the interpreter covers anything else.
#ifndef PG_PCE_H
#define PG_PCE_H

#include <stdint.h>

#include "../h6280/h6280.h"
#include "../recomp/native.h"

// Output picture: 256x240 from the middle of the visible area, sampled at
// the 5.37 MHz dot clock.
#define PCE_W 256
#define PCE_H 240
#define PCE_AUDIO_RATE 48000
#define PCE_MAX_SAMPLES 1024

// Input bits (active high here).
enum {
    PCE_UP = 1 << 0, PCE_RIGHT = 1 << 1, PCE_DOWN = 1 << 2, PCE_LEFT = 1 << 3,
    PCE_I = 1 << 4, PCE_II = 1 << 5, PCE_SELECT = 1 << 6, PCE_RUN = 1 << 7,
};

typedef struct {
    uint16_t frequency, tick_left;
    uint8_t control, balance, waveform[32], index, dda, noise_control;
    int32_t tick, noise_counter;
    uint32_t noise_seed;
} pce_psg_channel;

typedef struct {
    // registers
    uint8_t reg_index;
    uint16_t mawr, marr, vrr, vwr, cr, rcr, bxr, byr, mwr, hsr, hdr, vpr, vdw, vcr, dcr, sour, desr, lenr, dvssr;
    uint8_t status;
    int hsync, vsync;
    int vert_state, horz_state;
    int vd_triggered;
    int vert_to_go, horz_to_go, horz_steps;
    int raster_count;
    int dvssr_written, satb_countdown, dma_enabled;
    uint16_t byr_latched, bxr_latched;
    uint32_t bat_address, bat_address_mask;
    int bat_row, bat_column;
    uint16_t bat_tile_row[8];
    uint16_t sat[256];
    int sprites_this_line, sprite_row_index;
    uint16_t sprite_row[1024];
    uint16_t vram[0x8000];
} pce_vdc;

typedef struct pce {
    uint8_t *rom;          // 1 MB of HuCard space, mirrors laid out
    uint32_t rom_size;     // the image's own size
    uint8_t ram[0x2000];
    pce_vdc vdc;
    h6280 cpu;

    // VCE
    uint16_t palette[512];
    uint16_t vce_address;
    int ppc;               // master clocks per pixel: 4, 3 or 2
    int vce_height;        // 263, or 262 with the "blur" bit
    int pixel_clock;
    uint16_t pixel_data;
    int h, v;              // colour encoder position
    unsigned long video_clock;   // master clocks done
    unsigned long frame_base;    // master clock where the current frame's slices start
    uint16_t frame[PCE_H * PCE_W];

    // I/O
    uint8_t io_buffer;
    uint8_t pad_sel, pad_clr;
    uint32_t inputs;
    int timer_on;
    uint32_t timer_load;          // 7.16 MHz clocks
    unsigned long timer_next;     // cpu clock of the next underflow
    int vdc_irq;

    // PSG
    pce_psg_channel ch[6];
    uint8_t psg_select, psg_balance, psg_enabled, lfo_frequency, lfo_control;
    uint16_t volume_table[32];
    unsigned long psg_ticks;      // 3.58 MHz ticks generated
    double out_tick;              // tick position of the next output sample
    int16_t samples[PCE_MAX_SAMPLES];
    int sample_count;
    float dc_in, dc_out;

    unsigned long frames;
    // recompiled code
    pg_native native;
    int native_ok;
    int translated;
    unsigned long interp_steps;
    uint8_t *missed;              // bit per (page, address) key: 256 * 65536 bits
    char status[1200];
} pce;

// image: a .pce file (a 512-byte copier header is skipped).
pce *pce_create(const uint8_t *image, uint32_t size, const char **error);
void pce_destroy(pce *p);
void pce_reset(pce *p);
int pce_recompile(pce *p, const uint32_t *extra, int extra_count, int check_each_insn);
void pce_set_inputs(pce *p, uint32_t bits);
// Runs one frame (59.8 Hz); returns the number of 48 kHz samples written.
int pce_run_frame(pce *p, uint32_t *pixels, int16_t *audio);
int pce_take_missed(pce *p, uint32_t *out, int max);
// RAM as the game sees it, without side effects (for tap-to-pick menus).
uint8_t pce_peek(pce *p, uint32_t a);
#endif
