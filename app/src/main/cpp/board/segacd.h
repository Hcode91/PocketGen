// SEGA Mega-CD / Sega CD board: a Mega Drive (board/md.c) with the Mega-CD
// unit on its expansion port. The unit's sub 68000 (12.5 MHz) with its 512 KB
// PRG-RAM, the 256 KB word RAM shared with the main 68000, the gate array's
// registers, the RF5C164 PCM chip and CD audio. There is no BIOS ROM: the
// boot is done here (the IP is loaded to main RAM, the SP to PRG-RAM), and the
// sub BIOS's entry points (_CDBIOS, _BURAM and the jump table at 5F00-) are
// served by the host, with the drive delivering sectors at 75 a second.
//
// Written from SEGA's Mega-CD hardware and BIOS manuals, with Genesis Plus GX
// (Eke-Eke) and MAME's segacd.cpp as references for details.
#ifndef PG_SEGACD_H
#define PG_SEGACD_H

#include <stdint.h>
#include <stdio.h>

#include "md.h"

#define SCD_MAX_TRACKS 99

typedef struct {
    FILE *file;
    long file_offset;        // byte offset of the track's first sector (INDEX 01) in its file
    uint32_t lba;            // absolute start (INDEX 01)
    uint32_t sectors;
    int audio;
    int sector_size;         // 2352 or 2048
} scd_track;

typedef struct {
    // registers 0-6 of the selected channel are latched here
    uint8_t env, pan, ls_lo, ls_hi, st;
    uint16_t fd;
    uint32_t addr;           // 16.11 fixed point
    int on;
} scd_pcm_channel;

typedef struct segacd {
    md *md;
    m68k sub;
    uint8_t *prg;            // 512 KB
    uint8_t *wram;           // 256 KB
    uint8_t bram[0x2000];
    uint8_t bios[0x20000];   // the main side's 128 KB: vectors and the SEGA header only

    // gate array, main side
    int sub_running, sub_busreq;     // SRES, SBRQ
    int ifl2;                        // level 2 interrupt asked of the sub CPU
    uint8_t main_wp, prg_bank;
    // word RAM: 2M mode, either CPU; 1M mode: two banks
    int mode_1m, ret, dmna;
    uint8_t comm_main, comm_sub;     // the flag bytes
    uint16_t comm_cmd[8], comm_stat[8];

    // gate array, sub side
    uint8_t led, int_mask, timer, timer_count_set;
    unsigned long timer_next;
    int timer_pending, gfx_pending;
    uint16_t cdc_mode;               // DD bits 8-10, EDT 15, DSR 14
    uint16_t dma_addr;
    uint16_t stopwatch;

    // graphics (stamp rotation and scaling into a cell-ordered image buffer)
    uint16_t stamp_size, stamp_map, buf_vcells, buf_start, buf_offset, buf_hdots, buf_vdots;
    int pm;                          // priority mode from the memory mode register
    unsigned long gfx_end;           // busy until (sub cycle); 0 when idle

    // the drive and the CDC (host side of the BIOS)
    scd_track track[SCD_MAX_TRACKS];
    int tracks;
    uint32_t disc_sectors;
    int reading;                     // sectors are arriving
    uint32_t read_lba, read_end;     // next sector to arrive; end (exclusive) for ROMREADN
    unsigned long next_sector;       // sub cycle the next one lands
    uint32_t buf_lba[8];
    int buf_count;
    uint8_t xfer[2352];              // the sector being transferred
    int xfer_words, xfer_pos, xfer_ready;
    uint32_t xfer_header;

    // CD audio
    int cdda_playing, cdda_repeat, cdda_track;
    uint32_t cdda_lba, cdda_end, cdda_loop_lba;
    int16_t cdda_buf[1176];          // one sector: 588 stereo frames
    int cdda_pos, cdda_have;
    double cdda_frac;
    int fader;

    // PCM (RF5C164)
    scd_pcm_channel pcm[8];
    uint8_t pcm_ram[0x10000];
    uint8_t pcm_sel, pcm_bank, pcm_on_mask, pcm_enable;
    double pcm_frac;
    int16_t pcm_prev;

    uint32_t content_crc;            // CRC-32 of the disc's first 16 sectors (header, IP, SP)

    // timing
    double sub_per_main;
    unsigned long frames;
    int vsync_flag;

    // recompiled code: both CPUs run code from RAM, so it is translated as it
    // shows up, and each instruction checks its bytes (code and dirty maps
    // are indexed by the CPU's own addresses)
    int native_wanted, sub_ok, compiles;
    pg_native sub_native;            // the main CPU's lives in md->native
    uint8_t *main_code, *main_dirty, *sub_code, *sub_dirty;
    uint32_t *missed[2];             // per CPU: addresses run on the interpreter (+1; 0 = empty)
    int missed_cap, missed_count[2], compiled_missed[2];
    uint8_t ran[2][0x2000];          // 2 KB pages that ran code, per CPU
    uint32_t *hints;                 // learned addresses: main, or sub with bit 31
    int nhints;
    unsigned long next_compile, compiled_steps;
    int translated[2];
    unsigned long interp_main, interp_sub;
    unsigned long hle_calls;
    char log[4096];
    char status[1200];
} segacd;

// cue: the .cue sheet; its .bin files are opened from the same folder.
segacd *segacd_create(const char *cue, const char **error);
// Turns on recompiled code; hints: addresses learned before (bit 31: sub CPU).
int segacd_recompile(segacd *s, const uint32_t *hints, int count);
int segacd_take_missed(segacd *s, uint32_t *out, int max);
void segacd_destroy(segacd *s);
int segacd_run_frame(segacd *s, uint32_t *pixels, int16_t *audio);
void segacd_set_pads(segacd *s, uint32_t pad1, uint32_t pad2);
// Main RAM (E00000-), word RAM (200000-) and, at C00000-C0FFFF, the VDP's
// video RAM, without side effects (tap menus).
uint8_t segacd_peek(segacd *s, uint32_t a);
#endif
