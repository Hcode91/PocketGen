// SEGA Mega Drive / Genesis board.
//
// Written from Charles MacDonald's VDP and hardware notes, with MAME's
// megadriv.cpp and 315_5313.cpp (BSD-3-Clause, David Haywood) as the reference
// for details: 68000 at 7.67 MHz, Z80 at 3.58 MHz with its 8 KB RAM, YM2612
// (ymfm) and the PSG, the VDP (two scrolling planes, window, 80 sprites,
// shadow/highlight, DMA) and 3-button pads. The 68000 runs as native code
// recompiled on the device from the user's cartridge; the Z80 runs the sound
// program the game uploads into its RAM, on the interpreter.
#ifndef PG_MD_H
#define PG_MD_H

#include <stdint.h>

#include "../m68k/m68k.h"
#include "../recomp/native.h"
#include "../z80/z80.h"
#include "sn76489.h"
#include "ym2612.h"

#define MD_W 320
#define MD_H 224
#define MD_AUDIO_RATE 48000
#define MD_MAX_SAMPLES 1024

// Pad bits.
enum {
    MD_UP = 1 << 0, MD_DOWN = 1 << 1, MD_LEFT = 1 << 2, MD_RIGHT = 1 << 3,
    MD_B = 1 << 4, MD_C = 1 << 5, MD_A = 1 << 6, MD_START = 1 << 7,
};

typedef struct md {
    uint8_t *rom;
    uint32_t rom_size;          // a power of two the ROM is mirrored in
    uint32_t rom_len;
    int pal, overseas;
    uint8_t ram[0x10000];
    uint8_t zram[0x2000];

    // VDP
    uint8_t vram[0x10000];
    uint16_t cram[64], vsram[40];
    uint8_t reg[32];
    uint16_t sat_cache[80 * 4];  // y/size/link words as written
    int cmd_pending;
    uint16_t cmd1;
    int code;
    uint32_t addr;
    int fill_pending;
    int vint_pending, hint_pending, hint_counter;
    int line, vblank;
    unsigned long line_start;   // 68000 cycle of this line's start

    // I/O
    uint8_t pad_data[3], pad_ctrl[3];
    uint32_t pads[2];
    int z80_busreq, z80_reset;  // the 68000 holds the bus / the Z80 is in reset
    uint32_t z80_bank;

    m68k cpu;
    z80 snd;
    unsigned long frames;
    unsigned long frame_base, z80_frame_base;  // both CPUs' cycle counts at the frame's start

    // sound, timed in 68000 cycles (the YM2612 shares its clock)
    pg_ym2612 *ym;
    pg_sn76489 psg;
    unsigned long ym_clocked;
    double ym_next, psg_next, out_next;
    int32_t ym_prev, ym_cur, psg_cur;
    int16_t samples[MD_MAX_SAMPLES];
    int sample_count;
    float dc_in, dc_out;

    uint32_t *frame;            // MD_W * MD_H being drawn

    // An add-on that takes over part of the 68000's map (the Mega-CD: its BIOS,
    // PRG-RAM window and word RAM below 0x400000, its registers at 0xA12000),
    // runs alongside each line and mixes its sound in. NULL for cartridges.
    void *ext;
    int (*ext_read)(void *ext, uint32_t a, int size, uint16_t *out);  // 1 if it handled the access
    int (*ext_write)(void *ext, uint32_t a, int size, uint16_t v);
    void (*ext_line)(void *ext, int line, unsigned long main_end);
    void (*ext_audio)(void *ext, int16_t *samples, int count);
    void (*ext_cpu_step)(m68k *z);                          // the 68000's interpreter step, if the add-on keeps its own
    int ext_watch_ram;                                       // nonzero: tell ext_ram_written about RAM writes
    void (*ext_ram_written)(void *ext, uint32_t offset);    // (code recompiled from RAM watches its bytes)

    // recompiled code
    pg_native native;
    int native_ok;
    int translated;
    unsigned long interp_steps;
    uint8_t *missed;            // one bit per word address in the ROM
    char status[1200];
} md;

// Loads a cartridge (raw .md/.bin/.gen, or interleaved .smd). NULL with *error set on failure.
md *md_create(const uint8_t *image, int size, const char **error);
void md_destroy(md *m);
void md_reset(md *m);
// The cartridge as loaded (de-interleaved), for content ids.
const uint8_t *md_rom(md *m, uint32_t *len);
int md_recompile(md *m, const uint32_t *extra, int extra_count, int check_each_insn);
void md_set_pads(md *m, uint32_t pad1, uint32_t pad2);
// Runs one frame. Returns the number of 48 kHz samples written.
int md_run_frame(md *m, uint32_t *pixels, int16_t *audio);
int md_take_missed(md *m, uint32_t *out, int max);
// One 68000 step on the interpreter (interrupts first), and taking interrupts
// alone: for add-ons that build their own recompiled code for the main CPU.
void md_cpu_step(m68k *z);
void md_cpu_take_interrupts(m68k *z);
// RAM as the game sees it (0xE00000-0xFFFFFF), without side effects (tap menus).
uint8_t md_peek(md *m, uint32_t a);
#endif
