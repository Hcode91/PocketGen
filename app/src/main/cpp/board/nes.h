// NES console for PocketGen: NROM, UxROM, MMC3 and AxROM cartridges
// (mappers 0, 2, 4 and 7),
// scanline PPU, APU,
// one controller. The CPU runs as recompiled native code built on the device
// from the user's own cartridge; the interpreter covers anything else.
// Written for PocketGen from the NESdev wiki's hardware documentation.
#ifndef PG_NES_H
#define PG_NES_H

#include <stdint.h>

#include "../m6502/m6502.h"
#include "../recomp/native.h"
#include "nes_apu.h"

#define NES_W 256
#define NES_H 224          // 240 lines minus 8 of overscan at top and bottom
#define NES_AUDIO_RATE 48000
#define NES_MAX_SAMPLES 1024

// Controller bits, in the order the pad shifts them out.
enum { NES_A = 1, NES_B = 2, NES_SELECT = 4, NES_START = 8, NES_UP = 16, NES_DOWN = 32, NES_LEFT = 64, NES_RIGHT = 128 };

typedef struct nes {
    // cartridge
    uint8_t *prg;
    int prg_size;
    int mapper;         // 0 NROM, 2 UxROM, 4 MMC3, 7 AxROM
    int prg_bank;       // UxROM: 16 KB bank at 8000-BFFF; AxROM: 32 KB bank
    int prg_banks;      // number of 16 KB banks
    uint32_t prg_map[4];  // PRG offset of each 8 KB slot at 8000/A000/C000/E000
    uint8_t *chr;       // CHR ROM, or chr_ram_buf
    int chr_size;
    uint32_t chr_map[8];  // CHR offset of each 1 KB slot
    uint8_t chr_ram_buf[0x2000];
    int chr_ram;
    int pal;            // 50 Hz console timing (European cartridges)
    int mirror;         // 0 horizontal, 1 vertical, 2 single screen A, 3 single screen B, 4 four screen
    // MMC3
    uint8_t mmc3_select, mmc3_regs[8];
    uint8_t irq_latch, irq_counter, irq_reload, irq_enabled;
    uint8_t prg_ram[0x2000];

    uint8_t ram[0x800];

    // PPU
    uint8_t vram[0x1000];  // 2 KB on the console; four-screen carts add 2 KB
    uint8_t palette[32];
    uint8_t oam[256];
    uint8_t ctrl, mask, status, oam_addr;
    uint16_t v, t;
    uint8_t fine_x, w, read_buffer;
    int scanline;
    uint8_t line_pixels[256];  // palette indices of the current line
    uint32_t frame[NES_W * 240];

    // input
    uint8_t pad, pad_shift, strobe;

    pg_nes_apu apu;
    unsigned long apu_cycles;   // CPU cycle the APU has been run up to
    int16_t samples[NES_MAX_SAMPLES];

    m6502 cpu;
    unsigned long frame_start;
    unsigned long frames;

    // recompiled code
    pg_native native;
    int native_ok;
    int translated;
    unsigned long interp_steps;
    uint8_t *missed;    // bitmap over recompiler keys reached only by the interpreter
    char status_text[1200];
} nes;

// Parses an iNES / NES 2.0 image. Returns NULL with *error set when the
// cartridge is not supported yet.
nes *nes_create(const uint8_t *image, int size, const char **error);
void nes_destroy(nes *n);
void nes_reset(nes *n);
int nes_recompile(nes *n, const uint32_t *extra, int extra_count);
void nes_set_pad(nes *n, uint8_t bits);
// Runs one frame. pixels: NES_W*NES_H ARGB. Returns the number of audio
// samples written to audio (about 800).
int nes_run_frame(nes *n, uint32_t *pixels, int16_t *audio);
int nes_take_missed(nes *n, uint32_t *out, int max);
// RAM as the game sees it, without side effects (for tap-to-pick menus).
uint8_t nes_peek(nes *n, uint32_t a);
#endif
