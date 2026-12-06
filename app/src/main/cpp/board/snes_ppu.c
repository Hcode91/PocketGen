// SNES PPU: registers and a scanline renderer. See snes.h.
#include <string.h>

#include "snes.h"

void snes_ppu_reset(snes_ppu *p) {
    memset(p, 0, sizeof *p);
    p->inidisp = 0x80;
    p->vmain = 0;
}

static uint16_t vtrans(snes_ppu *p, uint16_t a) {
    switch ((p->vmain >> 2) & 3) {
    case 1: a = (uint16_t)((a & 0xFF00) | ((a & 0x001F) << 3) | ((a >> 5) & 7)); break;
    case 2: a = (uint16_t)((a & 0xFE00) | ((a & 0x003F) << 3) | ((a >> 6) & 7)); break;
    case 3: a = (uint16_t)((a & 0xFC00) | ((a & 0x007F) << 3) | ((a >> 7) & 7)); break;
    }
    return a & 0x7FFF;
}
static void vinc(snes_ppu *p) {
    static const uint16_t inc[4] = {1, 32, 128, 128};
    p->vaddr = (uint16_t)(p->vaddr + inc[p->vmain & 3]);
}
static int16_t sext13(int v) { return (int16_t)((v & 0x1FFF) ^ 0x1000) - 0x1000; }

void snes_ppu_write(snes *s, uint16_t a, uint8_t v) {
    snes_ppu *p = &s->ppu;
    int r = a & 0x3F;
    switch (r) {
    case 0x00: p->inidisp = v; break;
    case 0x01: p->obsel = v; break;
    case 0x02: p->oam_reload = (uint16_t)((p->oam_reload & 0x100) | v); p->oamaddr = (uint16_t)(p->oam_reload << 1); break;
    case 0x03:
        p->oam_reload = (uint16_t)((p->oam_reload & 0xFF) | (v & 1) << 8);
        p->oam_prio = v >> 7;
        p->oamaddr = (uint16_t)(p->oam_reload << 1);
        break;
    case 0x04: {
        uint16_t ad = p->oamaddr & 0x3FF;
        if (ad >= 0x200) p->oam[0x200 + (ad & 0x1F)] = v;
        else if (!(ad & 1)) p->oam_latch = v;
        else { p->oam[ad - 1] = p->oam_latch; p->oam[ad] = v; }
        p->oamaddr = (uint16_t)((p->oamaddr + 1) & 0x3FF);
        break;
    }
    case 0x05: p->bgmode = v; break;
    case 0x06: p->mosaic = v; break;
    case 0x07: case 0x08: case 0x09: case 0x0A: p->bgsc[r - 7] = v; break;
    case 0x0B: case 0x0C: p->bgnba[r - 0x0B] = v; break;
    case 0x0D: case 0x0F: case 0x11: case 0x13: {
        int bg = (r - 0x0D) >> 1;
        if (r == 0x0D) { p->m7hofs = sext13(v << 8 | p->m7_latch); p->m7_latch = v; }
        p->hofs[bg] = (uint16_t)(((v << 8) | (p->bgofs_latch & ~7) | ((p->hofs[bg] >> 8) & 7)) & 0x3FF);
        p->bgofs_latch = v;
        break;
    }
    case 0x0E: case 0x10: case 0x12: case 0x14: {
        int bg = (r - 0x0E) >> 1;
        if (r == 0x0E) { p->m7vofs = sext13(v << 8 | p->m7_latch); p->m7_latch = v; }
        p->vofs[bg] = (uint16_t)(((v << 8) | p->bgofs_latch) & 0x3FF);
        p->bgofs_latch = v;
        break;
    }
    case 0x15: p->vmain = v; break;
    case 0x16: p->vaddr = (uint16_t)((p->vaddr & 0xFF00) | v); p->vread = p->vram[vtrans(p, p->vaddr)]; break;
    case 0x17: p->vaddr = (uint16_t)((p->vaddr & 0x00FF) | v << 8); p->vread = p->vram[vtrans(p, p->vaddr)]; break;
    case 0x18: {
        uint16_t ad = vtrans(p, p->vaddr);
        p->vram[ad] = (uint16_t)((p->vram[ad] & 0xFF00) | v);
        if (!(p->vmain & 0x80)) vinc(p);
        break;
    }
    case 0x19: {
        uint16_t ad = vtrans(p, p->vaddr);
        p->vram[ad] = (uint16_t)((p->vram[ad] & 0x00FF) | v << 8);
        if (p->vmain & 0x80) vinc(p);
        break;
    }
    case 0x1A: p->m7sel = v; break;
    case 0x1B: case 0x1C: case 0x1D: case 0x1E:
        p->m7[r - 0x1B] = (int16_t)(v << 8 | p->m7_latch);
        p->m7_latch = v;
        break;
    case 0x1F: case 0x20:
        p->m7[r - 0x1B] = sext13(v << 8 | p->m7_latch);
        p->m7_latch = v;
        break;
    case 0x21: p->cgaddr = (uint16_t)(v << 1); break;
    case 0x22:
        if (!(p->cgaddr & 1)) p->cg_latch = v;
        else p->cgram[p->cgaddr >> 1] = (uint16_t)(((v & 0x7F) << 8) | p->cg_latch);
        p->cgaddr = (uint16_t)((p->cgaddr + 1) & 0x1FF);
        break;
    case 0x23: case 0x24: case 0x25: p->wsel[r - 0x23] = v; break;
    case 0x26: case 0x27: case 0x28: case 0x29: p->wh[r - 0x26] = v; break;
    case 0x2A: case 0x2B: p->wlog[r - 0x2A] = v; break;
    case 0x2C: p->tm = v; break;
    case 0x2D: p->ts = v; break;
    case 0x2E: p->tmw = v; break;
    case 0x2F: p->tsw = v; break;
    case 0x30: p->cgwsel = v; break;
    case 0x31: p->cgadsub = v; break;
    case 0x32:
        if (v & 0x20) p->fixed[0] = v & 31;
        if (v & 0x40) p->fixed[1] = v & 31;
        if (v & 0x80) p->fixed[2] = v & 31;
        break;
    case 0x33: p->setini = v; break;
    }
}

uint8_t snes_ppu_read(snes *s, uint16_t a) {
    snes_ppu *p = &s->ppu;
    int r = a & 0x3F;
    switch (r) {
    case 0x34: case 0x35: case 0x36: {
        int32_t m = (int32_t)p->m7[0] * (int8_t)(p->m7[1] >> 8);
        return p->ppu1_open = (uint8_t)(m >> ((r - 0x34) * 8));
    }
    case 0x38: {
        uint16_t ad = p->oamaddr & 0x3FF;
        uint8_t v = ad >= 0x200 ? p->oam[0x200 + (ad & 0x1F)] : p->oam[ad];
        p->oamaddr = (uint16_t)((p->oamaddr + 1) & 0x3FF);
        return p->ppu1_open = v;
    }
    case 0x39: {
        uint8_t v = (uint8_t)p->vread;
        if (!(p->vmain & 0x80)) { p->vread = p->vram[vtrans(p, p->vaddr)]; vinc(p); }
        return p->ppu1_open = v;
    }
    case 0x3A: {
        uint8_t v = (uint8_t)(p->vread >> 8);
        if (p->vmain & 0x80) { p->vread = p->vram[vtrans(p, p->vaddr)]; vinc(p); }
        return p->ppu1_open = v;
    }
    case 0x3B: {
        uint16_t c = p->cgram[p->cgaddr >> 1];
        uint8_t v = (p->cgaddr & 1) ? (uint8_t)((c >> 8) | (p->ppu2_open & 0x80)) : (uint8_t)c;
        p->cgaddr = (uint16_t)((p->cgaddr + 1) & 0x1FF);
        return p->ppu2_open = v;
    }
    case 0x3C: {
        uint8_t v = p->hv_hi[0] ? (uint8_t)((p->hcount >> 8 & 1) | (p->ppu2_open & 0xFE)) : (uint8_t)p->hcount;
        p->hv_hi[0] ^= 1;
        return p->ppu2_open = v;
    }
    case 0x3D: {
        uint8_t v = p->hv_hi[1] ? (uint8_t)((p->vcount >> 8 & 1) | (p->ppu2_open & 0xFE)) : (uint8_t)p->vcount;
        p->hv_hi[1] ^= 1;
        return p->ppu2_open = v;
    }
    case 0x3E: return p->ppu1_open = (uint8_t)((p->stat77 & 0xC0) | 0x01 | (p->ppu1_open & 0x10));
    case 0x3F: {
        uint8_t v = (uint8_t)((p->frame_odd ? 0x80 : 0) | (p->stat78 & 0x40) | 0x03 | (p->ppu2_open & 0x20));
        p->stat78 &= (uint8_t)~0x40;
        p->hv_hi[0] = p->hv_hi[1] = 0;
        return p->ppu2_open = v;
    }
    }
    return p->ppu1_open;
}

// ---------------------------------------------------------------------------
// Rendering

typedef struct {
    uint16_t col[SNES_W];
    uint8_t pri[SNES_W];   // 0/1 (sprites: 0-3)
    uint8_t op[SNES_W];    // opaque
    uint8_t math[SNES_W];  // sprites: palette 4-7 takes part in colour maths
} layer_line;

static const uint8_t obj_sizes[8][2][2] = {
    {{8, 8}, {16, 16}}, {{8, 8}, {32, 32}}, {{8, 8}, {64, 64}}, {{16, 16}, {32, 32}},
    {{16, 16}, {64, 64}}, {{32, 32}, {64, 64}}, {{16, 32}, {32, 64}}, {{16, 32}, {32, 32}},
};

static uint16_t direct_color(int c, int pal) {
    int r = (c & 7) << 2 | (pal & 1) << 1;
    int g = ((c >> 3) & 7) << 2 | (pal & 2);
    int b = ((c >> 6) & 3) << 3 | (pal & 4);
    return (uint16_t)(r | g << 5 | b << 10);
}

// One tile row's pixel: returns the colour number (0 transparent).
static inline int tile_pixel(const uint16_t *vram, uint32_t addr, int bpp, int px) {
    int sh = 7 - px, c = 0;
    for (int k = 0; k < bpp / 2; k++) {
        uint16_t w = vram[(addr + 8 * k) & 0x7FFF];
        c |= ((w >> sh) & 1) << (2 * k);
        c |= ((w >> (8 + sh)) & 1) << (2 * k + 1);
    }
    return c;
}

static void render_bg(snes *s, int bg, int bpp, int row, layer_line *out) {
    snes_ppu *p = &s->ppu;
    int mode = p->bgmode & 7;
    int hires = mode == 5 || mode == 6;
    int big = (p->bgmode >> (4 + bg)) & 1;
    int tw = (big || hires) ? 16 : 8, th = big ? 16 : 8;
    uint8_t sc = p->bgsc[bg];
    uint32_t base = (uint32_t)(sc & 0xFC) << 8;
    int wide = sc & 1, tall = sc & 2;
    uint32_t chr = (uint32_t)((p->bgnba[bg >> 1] >> ((bg & 1) * 4)) & 15) << 12;
    int pal_base = mode == 0 ? bg * 32 : 0;
    int direct = bpp == 8 && (p->cgwsel & 1);
    int mos = (p->mosaic >> bg) & 1 ? (p->mosaic >> 4) + 1 : 1;
    int y0 = row - row % mos;
    // hi-res modes with interlace draw 448 lines; show the even field's lines
    if (hires && (p->setini & 1)) y0 *= 2;
    int opt = mode == 2 || mode == 4 || mode == 6;
    int hofs0 = p->hofs[bg], vofs0 = p->vofs[bg];
    for (int x = 0; x < SNES_W; x++) {
        int sx = x - x % mos;
        int hofs = hofs0, vofs = vofs0;
        if (opt && bg < 2) {
            int col = (sx + (hofs0 & 7)) >> 3;
            if (col > 0) {
                // offsets come from BG3's map, one entry per column
                uint8_t sc3 = p->bgsc[2];
                uint32_t b3 = (uint32_t)(sc3 & 0xFC) << 8;
                int tx = ((col - 1) + (p->hofs[2] >> 3)) & 63, ty = (p->vofs[2] >> 3) & 63;
                uint32_t off = (uint32_t)((tx & 31) + (ty & 31) * 32);
                if ((tx & 32) && (sc3 & 1)) off += 0x400;
                uint16_t eh = p->vram[(b3 + off) & 0x7FFF];
                uint16_t ev = 0;
                if (mode != 4) {
                    int ty2 = (ty + 1) & 63;
                    uint32_t off2 = (uint32_t)((tx & 31) + (ty2 & 31) * 32);
                    if ((tx & 32) && (sc3 & 1)) off2 += 0x400;
                    ev = p->vram[(b3 + off2) & 0x7FFF];
                } else if (eh & 0x8000) { ev = eh; eh = 0; }
                uint16_t bit = (uint16_t)(0x2000 << bg);
                if (eh & bit) hofs = (eh & 0x3F8) | (hofs0 & 7);
                if (ev & bit) vofs = ev & 0x3FF;
            }
        }
        int xx = (hires ? sx * 2 : sx) + hofs, yy = y0 + vofs;
        int tx = (xx / tw) & 63, ty = (yy / th) & 63;
        uint32_t off = (uint32_t)((tx & 31) + (ty & 31) * 32);
        if ((tx & 32) && wide) off += 0x400;
        if ((ty & 32) && tall) off += wide ? 0x800 : 0x400;
        uint16_t e = p->vram[(base + off) & 0x7FFF];
        int px = xx % tw, py = yy % th;
        if (e & 0x4000) px = tw - 1 - px;
        if (e & 0x8000) py = th - 1 - py;
        int tile = (e & 0x3FF) + (px >> 3) + ((py >> 3) << 4);
        uint32_t addr = chr + (uint32_t)(tile & 0x3FF) * (uint32_t)(bpp * 4) + (uint32_t)(py & 7);
        int c = tile_pixel(p->vram, addr, bpp, px & 7);
        if (!c) { out->op[x] = 0; continue; }
        int pal = (e >> 10) & 7;
        out->op[x] = 1;
        out->pri[x] = (uint8_t)((e >> 13) & 1);
        if (direct) out->col[x] = direct_color(c, pal);
        else if (bpp == 2) out->col[x] = p->cgram[pal_base + pal * 4 + c];
        else if (bpp == 4) out->col[x] = p->cgram[pal * 16 + c];
        else out->col[x] = p->cgram[c];
    }
}

static int clip10(int v) { return (v & 0x2000) ? (v | ~1023) : (v & 1023); }

static void render_mode7(snes *s, int row, int extbg, layer_line *out) {
    snes_ppu *p = &s->ppu;
    int a = p->m7[0], b = p->m7[1], c = p->m7[2], d = p->m7[3];
    int cx = p->m7[4], cy = p->m7[5];
    int mos = (p->mosaic >> (extbg ? 1 : 0)) & 1 ? (p->mosaic >> 4) + 1 : 1;
    int y = row - row % mos;
    if (p->m7sel & 2) y = 255 - y;
    int hc = clip10(p->m7hofs - cx), vc = clip10(p->m7vofs - cy);
    int psx = ((a * hc) & ~63) + ((b * vc) & ~63) + ((b * y) & ~63) + (cx << 8);
    int psy = ((c * hc) & ~63) + ((d * vc) & ~63) + ((d * y) & ~63) + (cy << 8);
    int rep = p->m7sel >> 6;
    for (int x = 0; x < SNES_W; x++) {
        int sx = x - x % mos;
        if (p->m7sel & 1) sx = 255 - sx;
        int px = (psx + a * sx) >> 8, py = (psy + c * sx) >> 8;
        int outside = (px | py) & ~1023;
        int tile;
        if (outside && rep == 2) { out->op[x] = 0; continue; }
        if (outside && rep == 3) tile = 0;
        else tile = p->vram[((py >> 3) & 127) * 128 + ((px >> 3) & 127)] & 0xFF;
        int pix = p->vram[(tile * 64 + (py & 7) * 8 + (px & 7)) & 0x7FFF] >> 8;
        if (extbg) {
            if (!(pix & 0x7F)) { out->op[x] = 0; continue; }
            out->op[x] = 1;
            out->pri[x] = (uint8_t)(pix >> 7);
            out->col[x] = p->cgram[pix & 0x7F];
        } else {
            if (!pix) { out->op[x] = 0; continue; }
            out->op[x] = 1;
            out->pri[x] = 0;
            out->col[x] = (p->cgwsel & 1) ? direct_color(pix, 0) : p->cgram[pix];
        }
    }
}

static void render_obj(snes *s, int row, layer_line *out) {
    snes_ppu *p = &s->ppu;
    memset(out->op, 0, sizeof out->op);
    int sz = p->obsel >> 5;
    uint32_t base = (uint32_t)(p->obsel & 7) << 13;
    uint32_t gap = (uint32_t)(((p->obsel >> 3) & 3) + 1) << 12;
    int first = p->oam_prio ? (p->oam_reload >> 1) & 0x7F : 0;
    int list[32], n = 0;
    for (int k = 0; k < 128; k++) {
        int i = (first + k) & 127;
        int hi = (p->oam[0x200 + (i >> 2)] >> ((i & 3) * 2)) & 3;
        int w = obj_sizes[sz][hi >> 1][0], h = obj_sizes[sz][hi >> 1][1];
        int x = p->oam[i * 4] | (hi & 1) << 8;
        if (x >= 256) x -= 512;
        int y = p->oam[i * 4 + 1];
        if (((row - y) & 0xFF) >= h) continue;
        if (x <= -w) continue;
        if (n == 32) { p->stat77 |= 0x40; break; }
        list[n++] = i;
    }
    int tiles = 0;
    for (int k = 0; k < n; k++) {
        int i = list[k];
        int hi = (p->oam[0x200 + (i >> 2)] >> ((i & 3) * 2)) & 3;
        int w = obj_sizes[sz][hi >> 1][0], h = obj_sizes[sz][hi >> 1][1];
        int x = p->oam[i * 4] | (hi & 1) << 8;
        if (x >= 256) x -= 512;
        int y = p->oam[i * 4 + 1];
        uint8_t attr = p->oam[i * 4 + 3];
        int name = p->oam[i * 4 + 2] | (attr & 1) << 8;
        int ly = (row - y) & 0xFF;
        if (attr & 0x80) ly = h - 1 - ly;
        int pal = 128 + ((attr >> 1) & 7) * 16, pri = (attr >> 4) & 3;
        for (int cxk = 0; cxk < w / 8; cxk++) {
            int sx = x + cxk * 8;
            if (sx <= -8 || sx >= 256) continue;
            if (++tiles > 34) { p->stat77 |= 0x80; break; }
            int cx = (attr & 0x40) ? (w / 8 - 1 - cxk) : cxk;
            int t = (((name >> 4) + (ly >> 3)) & 15) << 4 | ((name + cx) & 15);
            uint32_t addr = base + ((name & 0x100) ? gap : 0) + (uint32_t)t * 16 + (uint32_t)(ly & 7);
            for (int px = 0; px < 8; px++) {
                int xx = sx + px;
                if (xx < 0 || xx >= 256 || out->op[xx]) continue;
                int c = tile_pixel(p->vram, addr, 4, (attr & 0x40) ? 7 - px : px);
                if (!c) continue;
                out->op[xx] = 1;
                out->col[xx] = p->cgram[pal + c];
                out->pri[xx] = (uint8_t)pri;
                out->math[xx] = (uint8_t)(pal >= 192);
            }
        }
    }
}

// Window mask for a layer (0-3 BG, 4 OBJ, 5 colour) at every x.
static void window_mask(snes_ppu *p, int layer, uint8_t *m) {
    int sel = (p->wsel[layer >> 1] >> ((layer & 1) * 4)) & 15;
    int logic = layer < 4 ? (p->wlog[0] >> (layer * 2)) & 3 : (p->wlog[1] >> ((layer - 4) * 2)) & 3;
    int e1 = sel & 2, i1 = sel & 1, e2 = sel & 8, i2 = sel & 4;
    for (int x = 0; x < SNES_W; x++) {
        int w1 = (x >= p->wh[0] && x <= p->wh[1]) ^ (i1 ? 1 : 0);
        int w2 = (x >= p->wh[2] && x <= p->wh[3]) ^ (i2 ? 1 : 0);
        int r;
        if (e1 && e2) {
            switch (logic) {
            case 0: r = w1 | w2; break;
            case 1: r = w1 & w2; break;
            case 2: r = w1 ^ w2; break;
            default: r = !(w1 ^ w2); break;
            }
        } else if (e1) r = w1;
        else if (e2) r = w2;
        else r = 0;
        m[x] = (uint8_t)r;
    }
}

static const uint8_t bpp_of[8][4] = {
    {2, 2, 2, 2}, {4, 4, 2, 0}, {4, 4, 0, 0}, {8, 4, 0, 0}, {8, 2, 0, 0}, {4, 2, 0, 0}, {4, 0, 0, 0}, {8, 0, 0, 0},
};

void snes_ppu_render_line(snes *s, int line) {
    snes_ppu *p = &s->ppu;
    int row = line - 1;
    uint32_t *dst = &s->pixels[row * SNES_W];
    if (p->inidisp & 0x80) { memset(dst, 0, SNES_W * 4); return; }
    int mode = p->bgmode & 7;
    static layer_line bgl[4], obj;
    int zbg[4][2], zobj[4];
    memset(zbg, 0, sizeof zbg);
    switch (mode) {
    case 0:
        zobj[0] = 3; zobj[1] = 6; zobj[2] = 9; zobj[3] = 12;
        zbg[0][0] = 8; zbg[0][1] = 11; zbg[1][0] = 7; zbg[1][1] = 10;
        zbg[2][0] = 2; zbg[2][1] = 5; zbg[3][0] = 1; zbg[3][1] = 4;
        break;
    case 1:
        if (p->bgmode & 8) {
            zobj[0] = 2; zobj[1] = 3; zobj[2] = 6; zobj[3] = 9;
            zbg[0][0] = 5; zbg[0][1] = 8; zbg[1][0] = 4; zbg[1][1] = 7; zbg[2][0] = 1; zbg[2][1] = 10;
        } else {
            zobj[0] = 2; zobj[1] = 4; zobj[2] = 7; zobj[3] = 10;
            zbg[0][0] = 6; zbg[0][1] = 9; zbg[1][0] = 5; zbg[1][1] = 8; zbg[2][0] = 1; zbg[2][1] = 3;
        }
        break;
    case 6:
        zobj[0] = 1; zobj[1] = 3; zobj[2] = 4; zobj[3] = 6;
        zbg[0][0] = 2; zbg[0][1] = 5;
        break;
    case 7:
        zobj[0] = 2; zobj[1] = 4; zobj[2] = 6; zobj[3] = 7;
        zbg[0][0] = 3; zbg[0][1] = 3; zbg[1][0] = 1; zbg[1][1] = 5;
        break;
    default:
        zobj[0] = 2; zobj[1] = 4; zobj[2] = 6; zobj[3] = 8;
        zbg[0][0] = 3; zbg[0][1] = 7; zbg[1][0] = 1; zbg[1][1] = 5;
        break;
    }
    uint8_t used = (uint8_t)(p->tm | p->ts);
    int nbg = 0;
    for (int b = 0; b < 4; b++) {
        int bpp = bpp_of[mode][b];
        if (mode == 7 && b == 1 && (p->setini & 0x40)) bpp = 8;
        if (!bpp || !(used & (1 << b))) { memset(bgl[b].op, 0, SNES_W); continue; }
        nbg = b + 1;
        if (mode == 7) render_mode7(s, row, b == 1, &bgl[b]);
        else render_bg(s, b, bpp, row, &bgl[b]);
    }
    (void)nbg;
    if (used & 0x10) render_obj(s, row, &obj);
    else memset(obj.op, 0, SNES_W);

    static uint8_t win[6][SNES_W];
    uint8_t wanted = (uint8_t)(p->tmw | p->tsw);
    for (int l = 0; l < 5; l++) if (wanted & (1 << l)) window_mask(p, l, win[l]);
    window_mask(p, 5, win[5]);

    uint16_t back = p->cgram[0];
    uint16_t fixed = (uint16_t)(p->fixed[0] | p->fixed[1] << 5 | p->fixed[2] << 10);
    int bright = p->inidisp & 15;
    for (int x = 0; x < SNES_W; x++) {
        // main and sub screen: frontmost opaque pixel of the enabled layers
        uint16_t mc = back, sc = fixed;
        int ml = 5, sl = 5, mz = 0, sz = 0, mmath = 1;
        for (int b = 0; b < 4; b++) {
            if (!bgl[b].op[x]) continue;
            int z = zbg[b][bgl[b].pri[x]];
            if (!z) continue;
            if ((p->tm & (1 << b)) && !((p->tmw & (1 << b)) && win[b][x]) && z > mz) { mz = z; mc = bgl[b].col[x]; ml = b; }
            if ((p->ts & (1 << b)) && !((p->tsw & (1 << b)) && win[b][x]) && z > sz) { sz = z; sc = bgl[b].col[x]; sl = b; }
        }
        if (obj.op[x]) {
            int z = zobj[obj.pri[x]];
            if ((p->tm & 0x10) && !((p->tmw & 0x10) && win[4][x]) && z > mz) { mz = z; mc = obj.col[x]; ml = 4; mmath = obj.math[x]; }
            if ((p->ts & 0x10) && !((p->tsw & 0x10) && win[4][x]) && z > sz) { sz = z; sc = obj.col[x]; sl = 4; }
        }
        // colour window: clip to black, prevent maths
        int cw = win[5][x];
        int cm = (p->cgwsel >> 6) & 3, pm = (p->cgwsel >> 4) & 3;
        int clip = cm == 3 || (cm == 1 && !cw) || (cm == 2 && cw);
        int prevent = pm == 3 || (pm == 1 && !cw) || (pm == 2 && cw);
        int r = mc & 31, g = (mc >> 5) & 31, bl = (mc >> 10) & 31;
        if (clip) r = g = bl = 0;
        int enabled = (p->cgadsub >> (ml == 5 ? 5 : ml)) & 1;
        if (ml == 4 && !mmath) enabled = 0;
        if (enabled && !prevent) {
            uint16_t o = (p->cgwsel & 2) ? sc : fixed;
            int half = (p->cgadsub & 0x40) && !clip && !((p->cgwsel & 2) && sl == 5);
            int or_ = o & 31, og = (o >> 5) & 31, ob = (o >> 10) & 31;
            if (p->cgadsub & 0x80) { r -= or_; g -= og; bl -= ob; }
            else { r += or_; g += og; bl += ob; }
            if (half) { r >>= 1; g >>= 1; bl >>= 1; }
            r = r < 0 ? 0 : r > 31 ? 31 : r;
            g = g < 0 ? 0 : g > 31 ? 31 : g;
            bl = bl < 0 ? 0 : bl > 31 ? 31 : bl;
        }
        r = r * (bright + 1) >> 4;
        g = g * (bright + 1) >> 4;
        bl = bl * (bright + 1) >> 4;
        dst[x] = 0xFF000000u | (uint32_t)((r << 3 | r >> 2) << 16) | (uint32_t)((g << 3 | g >> 2) << 8) | (uint32_t)(bl << 3 | bl >> 2);
    }
}

void snes_ppu_vblank(snes *s) {
    snes_ppu *p = &s->ppu;
    if (!(p->inidisp & 0x80)) p->oamaddr = (uint16_t)(p->oam_reload << 1);
}
