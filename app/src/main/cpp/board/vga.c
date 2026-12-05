// EGA / VGA display. See vga.h.
#include "vga.h"

#include <string.h>

// Register sets the BIOS programs (misc, sequencer 0-4, CRTC 0-24, graphics
// controller 0-8, attribute controller 0-20), from the standard VGA tables.
typedef struct {
    int mode;
    uint8_t misc, seq[5], crtc[25], gc[9], attr[21];
} mode_regs;

#define PAL16 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F
#define PALEGA 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17
static const mode_regs modes[] = {
    {0x0D, 0x63, {0x03, 0x09, 0x0F, 0x00, 0x06},
     {0x2D, 0x27, 0x28, 0x90, 0x2B, 0x80, 0xBF, 0x1F, 0x00, 0xC0, 0, 0, 0, 0, 0, 0, 0x9C, 0x8E, 0x8F, 0x14, 0x00, 0x96, 0xB9, 0xE3, 0xFF},
     {0, 0, 0, 0, 0, 0x00, 0x05, 0x0F, 0xFF}, {PALEGA, 0x01, 0x00, 0x0F, 0x00, 0x00}},
    {0x0E, 0x63, {0x03, 0x01, 0x0F, 0x00, 0x06},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0xC0, 0, 0, 0, 0, 0, 0, 0x9C, 0x8E, 0x8F, 0x28, 0x00, 0x96, 0xB9, 0xE3, 0xFF},
     {0, 0, 0, 0, 0, 0x00, 0x05, 0x0F, 0xFF}, {PALEGA, 0x01, 0x00, 0x0F, 0x00, 0x00}},
    {0x10, 0xA3, {0x03, 0x01, 0x0F, 0x00, 0x06},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0x40, 0, 0, 0, 0, 0, 0, 0x83, 0x85, 0x5D, 0x28, 0x0F, 0x63, 0xBA, 0xE3, 0xFF},
     {0, 0, 0, 0, 0, 0x00, 0x05, 0x0F, 0xFF}, {PAL16, 0x01, 0x00, 0x0F, 0x00, 0x00}},
    {0x12, 0xE3, {0x03, 0x01, 0x0F, 0x00, 0x06},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E, 0x00, 0x40, 0, 0, 0, 0, 0, 0, 0xEA, 0x8C, 0xDF, 0x28, 0x00, 0xE7, 0x04, 0xE3, 0xFF},
     {0, 0, 0, 0, 0, 0x00, 0x05, 0x0F, 0xFF}, {PAL16, 0x01, 0x00, 0x0F, 0x00, 0x00}},
    {0x13, 0x63, {0x03, 0x01, 0x0F, 0x00, 0x0E},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0x41, 0, 0, 0, 0, 0, 0, 0x9C, 0x8E, 0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3, 0xFF},
     {0, 0, 0, 0, 0, 0x40, 0x05, 0x0F, 0xFF},
     {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x41, 0x00, 0x0F, 0x00, 0x00}},
};

static void default_dac(pg_vga *v, int mode) {
    if (mode == 0x13) {
        static const uint8_t cga[16][3] = {
            {0, 0, 0}, {0, 0, 42}, {0, 42, 0}, {0, 42, 42}, {42, 0, 0}, {42, 0, 42}, {42, 21, 0}, {42, 42, 42},
            {21, 21, 21}, {21, 21, 63}, {21, 63, 21}, {21, 63, 63}, {63, 21, 21}, {63, 21, 63}, {63, 63, 21}, {63, 63, 63},
        };
        static const uint8_t grey[16] = {0, 5, 8, 11, 14, 17, 20, 24, 28, 32, 36, 40, 45, 50, 56, 63};
        memcpy(v->dac, cga, sizeof cga);
        for (int i = 0; i < 16; i++) v->dac[16 + i][0] = v->dac[16 + i][1] = v->dac[16 + i][2] = grey[i];
        // 32-247: hues at three intensities and three saturations, as the BIOS
        // lays them out (approximated: games load their own palettes).
        static const uint8_t lev[3][3] = {{63, 31, 0}, {28, 14, 0}, {16, 8, 0}};
        int n = 32;
        for (int b = 0; b < 3; b++)
            for (int sat = 0; sat < 3; sat++) {
                int hi = lev[b][0], lo = sat == 0 ? lev[b][2] : sat == 1 ? lev[b][1] : (lev[b][0] * 3 / 4);
                for (int h = 0; h < 24 && n < 248; h++, n++) {
                    int seg = h / 4, f = h % 4, up = lo + (hi - lo) * f / 4, down = hi - (hi - lo) * f / 4;
                    int r, g, bl;
                    switch (seg) {
                    case 0: r = up; g = lo; bl = hi; break;
                    case 1: r = hi; g = lo; bl = down; break;
                    case 2: r = hi; g = up; bl = lo; break;
                    case 3: r = down; g = hi; bl = lo; break;
                    case 4: r = lo; g = hi; bl = up; break;
                    default: r = lo; g = down; bl = hi; break;
                    }
                    v->dac[n][0] = (uint8_t)r; v->dac[n][1] = (uint8_t)g; v->dac[n][2] = (uint8_t)bl;
                }
            }
        for (; n < 256; n++) v->dac[n][0] = v->dac[n][1] = v->dac[n][2] = 0;
    } else {
        // the EGA's 64 colours: bits 0-2 at 2/3, bits 3-5 at 1/3 (B G R b g r)
        for (int i = 0; i < 64; i++) {
            v->dac[i][0] = (uint8_t)((i & 4 ? 42 : 0) + (i & 32 ? 21 : 0));
            v->dac[i][1] = (uint8_t)((i & 2 ? 42 : 0) + (i & 16 ? 21 : 0));
            v->dac[i][2] = (uint8_t)((i & 1 ? 42 : 0) + (i & 8 ? 21 : 0));
        }
    }
}

void pg_vga_reset(pg_vga *v) {
    memset(v, 0, sizeof *v);
    v->pel_mask = 0xFF;
}

int pg_vga_set_mode(pg_vga *v, int mode) {
    for (size_t i = 0; i < sizeof modes / sizeof modes[0]; i++) {
        const mode_regs *m = &modes[i];
        if (m->mode != mode) continue;
        v->misc = m->misc;
        memset(v->seq, 0, sizeof v->seq);
        memcpy(v->seq, m->seq, sizeof m->seq);
        memset(v->crtc, 0, sizeof v->crtc);
        memcpy(v->crtc, m->crtc, sizeof m->crtc);
        memset(v->gc, 0, sizeof v->gc);
        memcpy(v->gc, m->gc, sizeof m->gc);
        memset(v->attr, 0, sizeof v->attr);
        memcpy(v->attr, m->attr, sizeof m->attr);
        v->attr_flip = 0;
        v->pel_mask = 0xFF;
        default_dac(v, mode);
        memset(v->plane, 0, sizeof v->plane);
        v->active = 1;
        return 1;
    }
    v->active = 0;
    return 0;
}

static uint8_t alu(const pg_vga *v, uint8_t d, uint8_t latch) {
    switch ((v->gc[3] >> 3) & 3) {
    case 1: return d & latch;
    case 2: return d | latch;
    case 3: return d ^ latch;
    default: return d;
    }
}

void pg_vga_write(pg_vga *v, uint32_t off, uint8_t val) {
    off &= 0xFFFF;
    uint8_t mask_planes = v->seq[2] & 15;
    if (v->seq[4] & 8) {  // chain-4: the low two address bits pick the plane
        int p = off & 3;
        if (mask_planes & (1 << p)) v->plane[p][off & 0xFFFC] = val;
        return;
    }
    int rot = v->gc[3] & 7;
    uint8_t r = (uint8_t)((val >> rot) | (val << (8 - rot)));
    uint8_t bitmask = v->gc[8];
    int mode = v->gc[5] & 3;
    for (int p = 0; p < 4; p++) {
        if (!(mask_planes & (1 << p))) continue;
        uint8_t d, m = bitmask;
        switch (mode) {
        case 0:
            d = (v->gc[1] & (1 << p)) ? ((v->gc[0] & (1 << p)) ? 0xFF : 0x00) : r;
            d = alu(v, d, v->latch[p]);
            break;
        case 1:
            v->plane[p][off] = v->latch[p];
            continue;
        case 2:
            d = (val & (1 << p)) ? 0xFF : 0x00;
            d = alu(v, d, v->latch[p]);
            break;
        default:
            m = (uint8_t)(bitmask & r);
            d = (v->gc[0] & (1 << p)) ? 0xFF : 0x00;
            break;
        }
        v->plane[p][off] = (uint8_t)((d & m) | (v->latch[p] & ~m));
    }
}

uint8_t pg_vga_read(pg_vga *v, uint32_t off) {
    off &= 0xFFFF;
    if (v->seq[4] & 8) return v->plane[off & 3][off & 0xFFFC];
    for (int p = 0; p < 4; p++) v->latch[p] = v->plane[p][off];
    if (!(v->gc[5] & 8)) return v->latch[v->gc[4] & 3];
    // read mode 1: colour compare
    uint8_t res = 0xFF;
    for (int p = 0; p < 4; p++) {
        if (!(v->gc[7] & (1 << p))) continue;
        uint8_t want = (v->gc[2] & (1 << p)) ? 0xFF : 0x00;
        res &= (uint8_t)~(v->latch[p] ^ want);
    }
    return res;
}

int pg_vga_in(pg_vga *v, uint16_t port, uint8_t *val) {
    switch (port) {
    case 0x3C0: *val = v->attr_index; return 1;
    case 0x3C1: *val = v->attr[v->attr_index & 31]; return 1;
    case 0x3C2: *val = 0x10; return 1;
    case 0x3C4: *val = v->seq_index; return 1;
    case 0x3C5: *val = v->seq[v->seq_index & 7]; return 1;
    case 0x3C6: *val = v->pel_mask; return 1;
    case 0x3C7: *val = 3; return 1;
    case 0x3C8: *val = v->dac_write; return 1;
    case 0x3C9:
        *val = v->dac[v->dac_read][v->dac_rstep];
        if (++v->dac_rstep == 3) { v->dac_rstep = 0; v->dac_read++; }
        return 1;
    case 0x3CC: *val = v->misc; return 1;
    case 0x3CE: *val = v->gc_index; return 1;
    case 0x3CF: *val = v->gc[v->gc_index & 15]; return 1;
    case 0x3B4: case 0x3D4: *val = v->crtc_index; return 1;
    case 0x3B5: case 0x3D5: *val = v->crtc[v->crtc_index & 31]; return 1;
    }
    return 0;
}

int pg_vga_out(pg_vga *v, uint16_t port, uint8_t val) {
    switch (port) {
    case 0x3C0:
        if (!v->attr_flip) v->attr_index = val;
        else v->attr[v->attr_index & 31] = val;
        v->attr_flip ^= 1;
        return 1;
    case 0x3C2: v->misc = val; return 1;
    case 0x3C4: v->seq_index = val; return 1;
    case 0x3C5: v->seq[v->seq_index & 7] = val; return 1;
    case 0x3C6: v->pel_mask = val; return 1;
    case 0x3C7: v->dac_read = val; v->dac_rstep = 0; return 1;
    case 0x3C8: v->dac_write = val; v->dac_wstep = 0; return 1;
    case 0x3C9:
        v->dac[v->dac_write][v->dac_wstep] = val & 63;
        if (++v->dac_wstep == 3) { v->dac_wstep = 0; v->dac_write++; }
        return 1;
    case 0x3CE: v->gc_index = val; return 1;
    case 0x3CF: v->gc[v->gc_index & 15] = val; return 1;
    case 0x3B4: case 0x3D4: v->crtc_index = val; return 1;
    case 0x3B5: case 0x3D5:
        if ((v->crtc_index & 31) < 8 && (v->crtc[0x11] & 0x80) && (v->crtc_index & 31) != 7) return 1;  // protected
        v->crtc[v->crtc_index & 31] = val;
        return 1;
    }
    return 0;
}

static uint32_t rgb(const pg_vga *v, int i) {
    i &= v->pel_mask;
    const uint8_t *c = v->dac[i & 255];
    return 0xFF000000u | (uint32_t)(c[0] * 255 / 63) << 16 | (uint32_t)(c[1] * 255 / 63) << 8 | (uint32_t)(c[2] * 255 / 63);
}

void pg_vga_render(const pg_vga *v, uint32_t *out, int width, int height) {
    const uint8_t *cr = v->crtc;
    int lines = (cr[0x12] | (cr[7] & 2) << 7 | (cr[7] & 0x40) << 3) + 1;
    int scan = ((cr[9] & 0x1F) + 1) * ((cr[9] & 0x80) ? 2 : 1);
    int rows = lines / scan;
    if (rows <= 0) rows = 200;
    int chars = cr[1] + 1;
    int vga256 = (v->gc[5] & 0x40) != 0;
    int pixels = vga256 ? chars * 4 : chars * 8;  // 256-colour: 4 pixels per character clock
    if (pixels <= 0 || pixels > 1024) pixels = 320;
    int shift = (cr[0x14] & 0x40) ? 2 : (cr[0x17] & 0x40) ? 0 : 1;
    unsigned start = (unsigned)(cr[0x0C] << 8 | cr[0x0D]);
    unsigned pitch = (unsigned)cr[0x13] * 2;
    int lc = (cr[0x18] | (cr[7] & 0x10) << 4 | (cr[9] & 0x40) << 3) / scan;
    int pan = v->attr[0x13] & 7;
    // 256-colour planes sample every other pel-pan step.
    if (vga256) pan >>= 1;
    uint32_t xs = (uint32_t)pixels * 65536u / (uint32_t)width;
    for (int y = 0; y < height; y++) {
        int row = y * rows / height;
        unsigned ma;
        int p = pan;
        if (row > lc) { ma = (unsigned)(row - lc - 1) * pitch; if (v->attr[0x10] & 0x20) p = 0; }
        else ma = start + (unsigned)row * pitch;
        uint32_t *o = out + y * width;
        for (int x = 0; x < width; x++) {
            int px = (int)(((uint32_t)x * xs) >> 16) + p;
            if (vga256) {
                unsigned a = ((ma + (unsigned)(px >> 2)) << shift) & 0xFFFF;
                o[x] = rgb(v, v->plane[px & 3][a]);
            } else {
                unsigned a = ((ma + (unsigned)(px >> 3)) << shift) & 0xFFFF;
                int bit = 7 - (px & 7), idx = 0;
                for (int q = 0; q < 4; q++) idx |= ((v->plane[q][a] >> bit) & 1) << q;
                idx &= v->attr[0x12] & 15;
                int c = v->attr[idx] & 63;
                if (v->attr[0x10] & 0x80) c = (c & 15) | (v->attr[0x14] & 3) << 4;
                c |= (v->attr[0x14] & 0x0C) << 4;
                o[x] = rgb(v, c);
            }
        }
    }
}
