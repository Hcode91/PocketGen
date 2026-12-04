// Commodore 64 (PAL) board for disk games.
//
// Written for PocketGen from public hardware documentation (the VIC-II article
// by Christian Bauer, the 6526 and 6581 data sheets, the 1541 disk format).
// No Commodore ROMs are used: the few KERNAL routines games call are done by
// the host (loading files from the user's .d64 image, the interrupt entry and
// exit code), and a public-domain font stands in for the character ROM.
// The 6510 runs as native code recompiled on the device from the game's own
// files as they load; the interpreter covers code that changes after loading.
#ifndef PG_C64_H
#define PG_C64_H

#include <stdint.h>

#include "../m6502/m6502.h"
#include "../recomp/native.h"

#define C64_W 384   // 320 pixels plus 32 of border each side
#define C64_H 272   // 200 lines plus 36 of border above and below
#define C64_AUDIO_RATE 48000
#define C64_MAX_SAMPLES 1200

// Input bits (active high here): joystick, then keys.
enum {
    C64_UP = 1 << 0, C64_DOWN = 1 << 1, C64_LEFT = 1 << 2, C64_RIGHT = 1 << 3, C64_FIRE = 1 << 4,
    C64_SPACE = 1 << 5, C64_RETURN = 1 << 6, C64_F1 = 1 << 7, C64_F3 = 1 << 8, C64_F5 = 1 << 9,
    C64_F7 = 1 << 10, C64_RUNSTOP = 1 << 11, C64_KEY_Y = 1 << 12, C64_KEY_N = 1 << 13,
    C64_KEY_1 = 1 << 14, C64_KEY_2 = 1 << 15,
    C64_JOY_PORT1 = 1 << 30,  // send the joystick to port 1 instead of port 2
};

typedef struct {
    char name[17];
    uint16_t load;
    uint32_t size;     // bytes after the load address
    uint8_t *data;
} c64_file;

typedef struct {
    uint16_t latch[2], count[2];
    uint8_t cra, crb;
    uint8_t icr_mask, icr_data;
    uint8_t pra, prb, ddra, ddrb;
    uint8_t tod[4], tod_alarm[4], tod_latched, tod_latch[4], tod_stopped;
    uint32_t tod_ticks;
} c64_cia;

typedef struct {
    uint32_t acc, shift;
    uint16_t freq, pw;
    uint8_t ctrl, ad, sr;
    int env, env_state;      // 0 attack, 1 decay/sustain, 2 release
    uint32_t rate_counter, exp_counter;
    int prev_msb;
} c64_voice;

typedef struct c64 {
    uint8_t ram[0x10000];
    uint8_t color[0x400];
    uint8_t kernal[0x2000];   // host-made stand-in (see c64.c)
    uint8_t chargen[0x1000];
    m6502 cpu;

    // VIC-II
    uint8_t vic[0x40];
    int raster;
    uint16_t raster_cmp;
    uint8_t irq_flags;        // $D019 low bits
    int bad_line;
    uint8_t frame[C64_H * C64_W];

    c64_cia cia[2];
    unsigned long cia_synced;      // cycle both CIAs have been run up to
    uint8_t port_dir, port_data;   // 6510 $00/$01

    // SID
    uint8_t sid[0x20];
    c64_voice voice[3];
    float flt_low, flt_band;
    double sample_pos;
    unsigned long sid_clock;
    int16_t samples[C64_MAX_SAMPLES];
    int sample_count;
    float dc_in, dc_out;

    uint32_t inputs;
    unsigned long frames;
    unsigned long frame_start;

    // disk
    c64_file *files;
    int file_count;
    int serial_file;           // file open on the (host) serial bus, -1 if none
    uint32_t serial_pos;

    // Code pages. Games unpack their code after loading it, so code is known
    // by the content of each 256-byte page it runs from: a snapshot is a page
    // address, its 256 bytes and the entry points seen in it. Snapshots come
    // from earlier sessions (compiled) or are taken while playing (learned).
    struct c64_snap {
        uint8_t page;
        uint8_t compiled;      // has native code (bank = index)
        uint16_t id;           // 13-bit id from the content, stable across sessions
        uint32_t hash;
        uint8_t data[256];
        uint8_t mask[32];      // bytes that are code (bit per offset); only these must match
        uint8_t opmask[32];    // opcode bytes among them
        uint8_t vmask[32];     // operand bytes the program rewrites (read at run time; needn't match)
        uint8_t cvmask[32];    // vmask as it was when this snapshot was compiled
        uint8_t entries[32];   // bit per offset
    } *snaps;
    int snap_count, snap_cap, compiled_count;
    uint16_t page_owner[256];  // snapshot (+1) matching the page's current content, 0 if unknown
    uint8_t page_checked[256]; // looked up since the last change (no match)
    uint32_t page_runs[256];   // instructions run from the page while it matched no snapshot
    uint8_t page_snaps[256];   // snapshots learned for the page (capped)

    // recompiled code
    pg_native native;
    int native_ok;
    int translated;
    unsigned long interp_steps;
    char status[1200];
    char error[256];
    int halted;                // stopped on something the host can't do
} c64;

c64 *c64_create(const uint8_t *d64, uint32_t size, const char **error);
void c64_destroy(c64 *c);
void c64_reset(c64 *c);
int c64_recompile(c64 *c, const uint32_t *extra, int extra_count, int check_each_insn);
void c64_set_inputs(c64 *c, uint32_t bits);
int c64_run_frame(c64 *c, uint32_t *pixels, int16_t *audio);
int c64_take_missed(c64 *c, uint32_t *out, int max);
// RAM as the game sees it, without side effects (for tap-to-pick menus);
// 0x1D000-0x1D03F read the VIC registers.
uint8_t c64_peek(c64 *c, uint32_t a);
#endif
