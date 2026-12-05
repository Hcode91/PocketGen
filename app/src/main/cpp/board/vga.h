// EGA / VGA display for the DOS board: four 64 KB planes behind the
// A0000-AFFFF window with the graphics controller's write modes, read modes
// and latches, the sequencer's map mask and chain-4, the attribute
// controller's palette, the 256-colour DAC and the CRTC registers that place
// the picture (start address, line offset, line compare, word / doubleword
// addressing). Planar 16-colour modes (0D, 0E, 10) and 256-colour modes
// (13 and unchained "mode X") are drawn. Written for PocketGen from the
// FreeVGA register documentation.
#ifndef PG_VGA_H
#define PG_VGA_H

#include <stdint.h>

typedef struct pg_vga {
    uint8_t plane[4][65536];
    uint8_t latch[4];
    uint8_t seq_index, seq[8];
    uint8_t gc_index, gc[16];
    uint8_t attr_index, attr[32], attr_flip;   // flip: 0 = next 3C0 write is an index
    uint8_t crtc_index, crtc[32];
    uint8_t misc;
    uint8_t dac[256][3];                       // 6-bit
    uint8_t dac_read, dac_write, dac_rstep, dac_wstep, pel_mask;
    uint8_t active;                            // the A0000 window belongs to the VGA
} pg_vga;

void pg_vga_reset(pg_vga *v);
// Programs the registers the way the BIOS does for a video mode (0D, 0E,
// 10, 12, 13); returns 0 for modes the VGA module doesn't draw.
int pg_vga_set_mode(pg_vga *v, int mode);
uint8_t pg_vga_read(pg_vga *v, uint32_t offset);      // offset in the 64 KB window
void pg_vga_write(pg_vga *v, uint32_t offset, uint8_t value);
// Port I/O for 3C0-3CF and 3D4/3D5 (3B4/3B5); returns 1 if the port is the VGA's.
int pg_vga_in(pg_vga *v, uint16_t port, uint8_t *value);
int pg_vga_out(pg_vga *v, uint16_t port, uint8_t value);
// Draws 200 (or 240 halved) lines into a 640-wide picture; 320-wide modes are
// doubled across.
void pg_vga_render(const pg_vga *v, uint32_t *out, int width, int height);
#endif
