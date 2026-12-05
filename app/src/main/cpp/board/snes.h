// Super Nintendo (NTSC) board.
//
// Written for PocketGen from fullsnes (nocash) and Anomie's register and
// timing notes: the 65C816 CPU (recompiled on the device from the user's
// cartridge; RAM code and the rest on the interpreter) with the three memory
// speeds, DMA and HDMA, multiply and divide, H/V timer interrupts and the
// automatic joypad read; the PPU drawn a line at a time (modes 0-7, sprites,
// windows, colour maths, mosaic); and the sound unit: SPC700 and S-DSP with
// PocketGen's own boot program in place of the console's IPL ROM. LoROM and
// HiROM cartridges with battery RAM.
#ifndef PG_SNES_H
#define PG_SNES_H

#include <stdint.h>

#include "../recomp/native.h"
#include "../w65816/w65.h"
#include "snes_dsp.h"
#include "spc700.h"

#define SNES_W 256
#define SNES_H 224
#define SNES_AUDIO_RATE 32000
#define SNES_MAX_SAMPLES 1024

// Pad bits, as the console reads them ($4218/$4219); the second pad's are 16 higher
enum {
    SNES_R = 1 << 4, SNES_L = 1 << 5, SNES_X = 1 << 6, SNES_A = 1 << 7,
    SNES_RIGHT = 1 << 8, SNES_LEFT = 1 << 9, SNES_DOWN = 1 << 10, SNES_UP = 1 << 11,
    SNES_START = 1 << 12, SNES_SELECT = 1 << 13, SNES_Y = 1 << 14, SNES_B = 1 << 15,
};

typedef struct {
    uint8_t dmap, bbad;
    uint16_t a1t;          // A-bus address
    uint8_t a1b;           // A-bus bank
    uint16_t das;          // byte count / HDMA indirect address
    uint8_t dasb;          // HDMA indirect bank
    uint16_t a2a;          // HDMA table address
    uint8_t ntrl;          // HDMA line counter
    uint8_t unused;
    int hdma_on, hdma_do;  // HDMA: still running this frame, transfer on this line
} snes_dma;

typedef struct {
    // registers
    uint8_t inidisp, obsel, bgmode, mosaic, setini;
    uint8_t bgsc[4], bgnba[2];
    uint16_t hofs[4], vofs[4];
    uint8_t bgofs_latch, bghofs_latch;
    uint8_t vmain;
    uint16_t vaddr, vread;
    uint8_t m7sel, m7_latch;
    int16_t m7[6];         // A B C D X Y (X, Y 13-bit signed)
    int16_t m7hofs, m7vofs;
    uint8_t cgadd_lo;      // CGRAM byte address low bit latch
    uint16_t cgaddr;       // byte address 0-511
    uint8_t cg_latch;
    uint16_t oamaddr, oam_reload;
    uint8_t oam_latch, oam_prio;
    uint8_t wsel[3], wh[4], wlog[2], tm, ts, tmw, tsw, cgwsel, cgadsub;
    uint8_t fixed[3];      // R G B, 0-31
    uint8_t mpy[3];
    uint16_t hcount, vcount;
    uint8_t hv_hi[2], ppu1_open, ppu2_open, stat77, stat78;
    int frame_odd;
    // memory
    uint16_t vram[0x8000];
    uint16_t cgram[256];
    uint8_t oam[544];
} snes_ppu;

typedef struct snes {
    // cartridge
    uint8_t *rom;
    uint32_t rom_size, rom_mask;
    uint8_t *sram;
    uint32_t sram_size;
    int hirom;
    // memory map: one entry per 8 KB of the 16 MB space
    uint8_t *rmap[2048];
    uint8_t *wmap[2048];
    uint8_t speed[2048];
    uint8_t wram[0x20000];
    uint32_t wram_addr;

    w65 cpu;
    unsigned long frames;
    uint32_t inputs;
    uint8_t open_bus;

    // timing
    int line;                  // 0-261
    unsigned long line_start;  // master clock at its start
    int in_vblank, vblank_line;
    uint8_t nmitimen, rdnmi, timeup, memsel, wrio;
    uint16_t htime, vtime;
    int irq_done_line;         // line whose timer IRQ already fired (-1 none)
    unsigned long joy_busy_until;
    uint16_t joy[4];
    uint8_t joy_strobe;
    uint32_t joy_shift[2];
    // multiply / divide
    uint8_t wrmpya, wrdivb;
    uint16_t wrdiv, rddiv, rdmpy;
    // DMA
    snes_dma dma[8];
    uint8_t hdmaen;

    snes_ppu ppu;
    uint32_t pixels[SNES_W * SNES_H];

    // sound unit
    spc700 spc;
    snes_dsp dsp;
    uint8_t aram[0x10000];
    uint8_t port_in[4], port_out[4];   // CPU -> SPC, SPC -> CPU
    uint8_t spc_control, dsp_addr;
    uint8_t timer_target[3], timer_stage[3], timer_out[3];
    int timer_tick[3];
    int64_t spc_due;           // SPC cycles owed, x master clock rate (may run a little ahead)
    unsigned long apu_master;  // master clock the sound unit was brought up to
    int dsp_phase;
    int16_t samples[SNES_MAX_SAMPLES];
    int sample_count;

    // recompiled code
    pg_native native;
    int native_ok;
    int translated;
    unsigned long interp_steps;
    uint32_t *missed;          // open-addressed set of keys + 1 run on the interpreter
    int missed_count;
    char status[1200];
} snes;

snes *snes_create(const uint8_t *image, int size, const char **error);
void snes_destroy(snes *s);
void snes_reset(snes *s);
// Learned entries: mx << 24 | bank << 16 | address.
int snes_recompile(snes *s, const uint32_t *extra, int extra_count, int check_each_insn);
void snes_set_inputs(snes *s, uint32_t bits);
// Runs one frame (60.1 Hz). Returns the number of 32 kHz samples written.
int snes_run_frame(snes *s, uint32_t *pixels, int16_t *audio);
int snes_take_missed(snes *s, uint32_t *out, int max);
// Work RAM ($7E0000-$7FFFFF) as the game sees it, without side effects (tap menus).
uint8_t snes_peek(snes *s, uint32_t a);
// CRC-32 of the cartridge (without a copier header), for its content id.
uint32_t snes_crc(snes *s);

// snes_ppu.c
void snes_ppu_reset(snes_ppu *p);
uint8_t snes_ppu_read(snes *s, uint16_t a);
void snes_ppu_write(snes *s, uint16_t a, uint8_t v);
void snes_ppu_render_line(snes *s, int line);  // 1..224
void snes_ppu_vblank(snes *s);
#endif
