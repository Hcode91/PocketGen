// A PAL Amiga 500 for PocketGen: a 68000 at 7.09 MHz with 512 KB of chip RAM
// and 512 KB of "slow" RAM, the OCS custom chips (Agnus: DMA, copper and
// blitter; Denise: bitplanes, sprites and collisions; Paula: interrupts, four
// audio channels and disk DMA), two 8520 CIAs (timers, time-of-day,
// keyboard, the joystick fire buttons and the floppy drive's control lines)
// and one floppy drive reading an ADF image, whose sectors are turned into the
// MFM tracks the disk DMA would see. Kickstart is not needed: the boot block
// runs as Kickstart would start it, and the few exec / trackdisk / graphics
// calls a boot block makes are done by the host. Written for PocketGen from
// the Amiga Hardware Reference Manual.
#ifndef PG_AMIGA_H
#define PG_AMIGA_H

#include <stdint.h>

#include "../m68k/m68krt.h"
#include "../recomp/native.h"

#define AMIGA_W 640               // hires pixels; lores pixels are doubled
#define AMIGA_H 256               // PAL display lines 0x2C-0x12B
#define AMIGA_AUDIO_RATE 48000
#define AMIGA_MAX_SAMPLES 1024
#define AMIGA_CHIP (512 * 1024)
#define AMIGA_SLOW (512 * 1024)
#define AMIGA_ADF 901120
#define AMIGA_TRACK_WORDS 6334    // one revolution of MFM at 2 us a bit, as words

typedef struct {
    uint8_t pra, prb, ddra, ddrb;
    uint16_t ta, tb, ta_latch, tb_latch;
    uint8_t cra, crb;
    uint32_t tod, tod_alarm, tod_latch;
    uint8_t tod_latched, tod_stopped;
    uint8_t icr, icr_mask;
    uint8_t sdr;
    unsigned long e_last;         // CPU cycle the timers were last brought up to date
} amiga_cia;

typedef struct {
    uint32_t lc, pt;              // location (latched) and pointer
    uint16_t len, count;          // length (words) and words left in this block
    uint16_t per, vol;
    uint16_t dat;                 // current data word (two samples)
    int which;                    // 0: high byte next, 1: low byte
    double clock;                 // colour clocks until the next sample
    int8_t out;
    uint8_t on;
} amiga_voice;

typedef struct {
    uint16_t pos, ctl, data, datb;
    uint32_t pt;
    int vstart, vstop, state;     // state 0: fetch control words, 1: waiting for vstart, 2: showing, 3: done
    uint8_t armed;
} amiga_sprite;

typedef struct amiga {
    m68k cpu;
    uint8_t *chip, *slow;
    uint8_t *adf;

    // custom chips
    uint16_t dmacon, intena, intreq, adkcon;
    uint16_t bplcon0, bplcon1, bplcon2, ddfstrt, ddfstop, diwstrt, diwstop;
    int16_t bpl1mod, bpl2mod;
    uint32_t bplpt[6];
    uint16_t color[32];
    uint32_t cop1lc, cop2lc, coppc;
    uint16_t copcon;
    int cop_state;                // 0 run, 1 waiting, 2 stopped for the frame
    uint16_t cop_ir1, cop_ir2;
    unsigned long cop_time;       // CPU cycle of the copper's next step
    uint16_t clxcon, clxdat;
    uint16_t bltcon0, bltcon1, bltafwm, bltalwm;
    uint32_t bltpt[4];            // A B C D
    int16_t bltmod[4];
    uint16_t bltdat[3];           // A B C
    unsigned long blt_end;        // the blitter is busy until this cycle
    uint8_t blt_zero;
    uint16_t joy0dat, joy1dat, potgo;
    amiga_sprite spr[8];
    amiga_voice voice[4];

    // beam and the picture
    unsigned long frame_start, line_start, frames;
    int line;                     // 0-311
    uint16_t plane[6][64];        // the current line's fetched bitplane words
    int fetched_words, fetched_hires, fetch_done;
    int line_shown_start;         // lores x of the first fetched pixel
    struct { uint16_t hpos, reg, val; } ev[256];  // register writes during this line
    int nev;
    uint16_t line_color[32];      // colours at the start of this line
    uint16_t line_bplcon0, line_bplcon1, line_bplcon2;
    uint32_t frame[AMIGA_W * AMIGA_H];

    // CIAs
    amiga_cia cia[2];
    uint8_t kbd_queue[32];
    int kbd_head, kbd_tail;
    unsigned long kbd_next;       // cycle the keyboard may send its next byte
    int kbd_wait_ack;

    // floppy drive 0
    int motor, cyl, side, selected, disk_in;
    uint8_t prb_last;
    uint16_t mfm[AMIGA_TRACK_WORDS + 8];
    int mfm_track;                // the track mfm[] holds, -1 none
    unsigned long motor_since;
    uint32_t dskpt;
    uint16_t dsklen, dsklen_prev, dsksync;
    unsigned long dsk_end;        // disk DMA finishes at this cycle (0: idle)
    unsigned long next_index;

    // audio
    int16_t samples[AMIGA_MAX_SAMPLES];
    int sample_count;
    double sample_clock;
    float lp, dc_in, dc_out;

    // input
    uint32_t inputs;

    // HLE Kickstart
    uint32_t alloc_next;
    int hle_wait_frame;
    unsigned long hle_calls;

    // recompiled code
    pg_native native;
    int native_ok, native_wanted;
    uint8_t *codemap, *dirtymap;
    uint32_t *missed;
    int missed_cap, missed_count, compiled_missed;
    uint32_t *hints;
    int nhints;
    unsigned long interp_steps, compiled_steps, next_compile;
    int compiles, translated, code_changes;
    uint8_t ran_pages[(0xC80000 >> 11) + 1];  // one bit for each 256 bytes that ran code
    char status[1200];
    char log[2048];
    long trace;
} amiga;

// Inputs (joystick in port 2, its fire button, the left mouse button / port 1
// fire, and keys).
enum {
    AMIGA_UP = 1, AMIGA_DOWN = 2, AMIGA_LEFT = 4, AMIGA_RIGHT = 8, AMIGA_FIRE = 16,
    AMIGA_FIRE2 = 32,                 // port 1 fire (left mouse button)
    AMIGA_SPACE = 64, AMIGA_RETURN = 128, AMIGA_ESC = 256, AMIGA_F1 = 512, AMIGA_F2 = 1024,
    AMIGA_KEY1 = 2048, AMIGA_KEY2 = 4096,
};

// adf: the disk image (AMIGA_ADF bytes, copied).
amiga *amiga_create(const uint8_t *adf, long size, const char **error);
void amiga_destroy(amiga *a);
int amiga_recompile(amiga *a, const uint32_t *extra, int extra_count);
void amiga_set_inputs(amiga *a, uint32_t bits);
int amiga_run_frame(amiga *a, uint32_t *pixels, int16_t *audio);
int amiga_take_missed(amiga *a, uint32_t *out, int max);
uint8_t amiga_peek(amiga *a, uint32_t addr);
#endif
