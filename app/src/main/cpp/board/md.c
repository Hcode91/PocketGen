// Mega Drive board. See md.h.
#define _POSIX_C_SOURCE 200809L
#include "md.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/m68krecomp.h"

#define LINES_NTSC 262
#define LINES_PAL 313
#define MASTER_PER_LINE 3420                // master clocks per line
#define MAIN_DIV 7                          // 68000 = master / 7
#define Z80_DIV 15                          // Z80 = master / 15
#define MAIN_HZ_NTSC (53693175.0 / 7)
#define MAIN_HZ_PAL (53203424.0 / 7)
#define YM_CLOCKS_PER_SAMPLE 144            // 6 channels x 24 clocks
#define PSG_TICK (16.0 * Z80_DIV / MAIN_DIV) // a PSG step is 16 Z80 clocks, in 68000 cycles

typedef void (*m68k_run_fn)(m68k *z, unsigned long until);
extern const char pg_m68krt_text[];

static int lines_per_frame(md *m) { return m->pal ? LINES_PAL : LINES_NTSC; }
static unsigned long line_cycles(int line) { return (unsigned long)line * MASTER_PER_LINE / MAIN_DIV; }

// ---------------------------------------------------------------------------
// Sound (catches up to a 68000 cycle)

static void sound_catch_up(md *m, unsigned long now) {
    if (now > m->ym_clocked) {
        pg_ym2612_clock(m->ym, (uint32_t)(now - m->ym_clocked));
        m->ym_clocked = now;
    }
    double t = (double)now;
    double out_period = (m->pal ? MAIN_HZ_PAL : MAIN_HZ_NTSC) / MD_AUDIO_RATE;
    for (;;) {
        if (m->ym_next <= t && m->ym_next <= m->psg_next && m->ym_next <= m->out_next) {
            int32_t l, r;
            pg_ym2612_generate(m->ym, &l, &r);
            m->ym_prev = m->ym_cur;
            m->ym_cur = (l + r) / 2;
            m->ym_next += YM_CLOCKS_PER_SAMPLE;
        } else if (m->psg_next <= t && m->psg_next <= m->out_next) {
            m->psg_cur = pg_sn76489_tick(&m->psg);
            m->psg_next += PSG_TICK;
        } else if (m->out_next <= t) {
            double f = 1.0 - (m->ym_next - m->out_next) / YM_CLOCKS_PER_SAMPLE;
            if (f < 0) f = 0;
            if (f > 1) f = 1;
            float ym = (float)(m->ym_prev + (m->ym_cur - m->ym_prev) * f) / 32768.0f;
            float mix = ym * 0.8f + (float)m->psg_cur / 32768.0f * 0.25f;
            float out = mix - m->dc_in + 0.995f * m->dc_out;
            m->dc_in = mix;
            m->dc_out = out;
            int v = (int)(out * 0.9f * 32767.0f);
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            if (m->sample_count < MD_MAX_SAMPLES) m->samples[m->sample_count++] = (int16_t)v;
            m->out_next += out_period;
        } else {
            break;
        }
    }
}

// The 68000's clock as seen from the Z80, which runs behind it within a line.
static unsigned long z80_now(md *m) {
    unsigned long t = m->frame_base + (unsigned long)((double)(m->snd.cyc - m->z80_frame_base) * Z80_DIV / MAIN_DIV);
    return t > m->ym_clocked ? t : m->ym_clocked;
}

// ---------------------------------------------------------------------------
// VDP

static int h40(md *m) { return (m->reg[0x0C] & 0x81) != 0; }

static void update_irq(md *m) {
    int lvl = 0;
    if (m->vint_pending && (m->reg[1] & 0x20)) lvl = 6;
    else if (m->hint_pending && (m->reg[0] & 0x10)) lvl = 4;
    m->cpu.irq_level = lvl;
}

static void vram_write_byte(md *m, uint32_t a, uint8_t v) {
    a &= 0xFFFF;
    m->vram[a] = v;
    // the VDP keeps its own copy of the sprite y / size / link words
    uint32_t base = h40(m) ? (uint32_t)(m->reg[5] & 0x7E) << 9 : (uint32_t)(m->reg[5] & 0x7F) << 9;
    uint32_t size = h40(m) ? 0x280 : 0x200;
    if (a >= base && a < base + size) {
        uint32_t off = a - base;
        if ((off & 7) < 4) {
            int idx = (int)(off >> 3) * 4 + (int)((off & 7) >> 1);
            if (idx < 80 * 4) m->sat_cache[idx] = (uint16_t)(m->vram[a & ~1u] << 8 | m->vram[a | 1]);
        }
    }
}

static void vram_write_word(md *m, uint16_t v) {
    uint32_t a = m->addr & 0xFFFF;
    if (a & 1) v = (uint16_t)(v << 8 | v >> 8);
    vram_write_byte(m, a & ~1u, (uint8_t)(v >> 8));
    vram_write_byte(m, a | 1, (uint8_t)v);
}

static void addr_inc(md *m) { m->addr = (m->addr + m->reg[0x0F]) & 0xFFFF; }

static void data_write(md *m, uint16_t v) {
    m->cmd_pending = 0;
    if (m->fill_pending) {
        m->fill_pending = 0;
        uint32_t len = (uint32_t)(m->reg[0x13] | m->reg[0x14] << 8);
        vram_write_byte(m, m->addr ^ 1, (uint8_t)v);  // the first byte as written, then the fill byte
        for (uint32_t i = 0; i <= len; i++) {
            vram_write_byte(m, m->addr ^ 1, (uint8_t)(v >> 8));
            addr_inc(m);
        }
        m->reg[0x13] = m->reg[0x14] = 0;
        return;
    }
    switch (m->code & 0x0F) {
    case 1: vram_write_word(m, v); addr_inc(m); break;
    case 3: m->cram[(m->addr & 0x7E) >> 1] = v & 0x0EEE; addr_inc(m); break;
    case 5: if (((m->addr & 0x7E) >> 1) < 40) m->vsram[(m->addr & 0x7E) >> 1] = v & 0x7FF; addr_inc(m); break;
    }
}

static uint16_t data_read(md *m) {
    m->cmd_pending = 0;
    uint16_t v = 0;
    switch (m->code & 0x0F) {
    case 0: v = (uint16_t)(m->vram[m->addr & 0xFFFE] << 8 | m->vram[(m->addr & 0xFFFE) | 1]); break;
    case 4: { int i = (m->addr & 0x7E) >> 1; v = i < 40 ? m->vsram[i] : 0; break; }
    case 8: v = m->cram[(m->addr & 0x7E) >> 1]; break;
    }
    addr_inc(m);
    return v;
}

static uint16_t bus_read16(md *m, uint32_t a);

static void dma_68k(md *m) {
    uint32_t src = ((uint32_t)m->reg[0x15] | (uint32_t)m->reg[0x16] << 8 | (uint32_t)(m->reg[0x17] & 0x7F) << 16) << 1;
    uint32_t words = (uint32_t)(m->reg[0x13] | m->reg[0x14] << 8);
    if (!words) words = 0x10000;
    for (uint32_t i = 0; i < words; i++) {
        // the Mega-CD's word RAM hands the VDP each word one read late (games allow for it)
        uint16_t v = bus_read16(m, (m->ext && src >= 0x200000 && src < 0x240000) ? src - 2 : src);
        switch (m->code & 0x0F) {
        case 1: vram_write_word(m, v); break;
        case 3: m->cram[(m->addr & 0x7E) >> 1] = v & 0x0EEE; break;
        case 5: if (((m->addr & 0x7E) >> 1) < 40) m->vsram[(m->addr & 0x7E) >> 1] = v & 0x7FF; break;
        }
        addr_inc(m);
        src = (src & 0xFE0000) | ((src + 2) & 0x1FFFF);  // the source wraps in 128 KB
    }
    src >>= 1;
    m->reg[0x13] = m->reg[0x14] = 0;
    m->reg[0x15] = (uint8_t)src;
    m->reg[0x16] = (uint8_t)(src >> 8);
    // the 68000 waits while the VDP reads its bus
    int blank = m->vblank || !(m->reg[1] & 0x40);
    unsigned per_line = blank ? (h40(m) ? 205 : 167) : (h40(m) ? 18 : 16);
    m->cpu.cyc += (unsigned long)words * 2 * (MASTER_PER_LINE / MAIN_DIV) / per_line;
}

static void dma_copy(md *m) {
    uint32_t src = (uint32_t)(m->reg[0x15] | m->reg[0x16] << 8);
    uint32_t len = (uint32_t)(m->reg[0x13] | m->reg[0x14] << 8);
    if (!len) len = 0x10000;
    for (uint32_t i = 0; i < len; i++) {
        vram_write_byte(m, m->addr, m->vram[src & 0xFFFF]);
        src++;
        addr_inc(m);
    }
    m->reg[0x13] = m->reg[0x14] = 0;
}

static void ctrl_write(md *m, uint16_t v) {
    m->fill_pending = 0;
    if (m->cmd_pending) {
        m->cmd_pending = 0;
        m->code = (m->code & 3) | ((v >> 2) & 0x3C);
        m->addr = (m->addr & 0x3FFF) | (uint32_t)(v & 3) << 14;
        if ((m->code & 0x20) && (m->reg[1] & 0x10)) {
            switch (m->reg[0x17] >> 6) {
            case 0: case 1: dma_68k(m); break;
            case 2: m->fill_pending = 1; break;
            case 3: dma_copy(m); break;
            }
        }
        return;
    }
    if ((v & 0xC000) == 0x8000) {
        int r = (v >> 8) & 0x1F;
        if (r < 24) {
            m->reg[r] = (uint8_t)v;
            if (r == 0 || r == 1) update_irq(m);
        }
        return;
    }
    m->cmd_pending = 1;
    m->cmd1 = v;
    m->code = (m->code & 0x3C) | (v >> 14);
    m->addr = (m->addr & 0xC000) | (v & 0x3FFF);
}

static uint16_t hv_counter(md *m) {
    unsigned long in_line = m->cpu.cyc - m->line_start;
    double f = (double)in_line / ((double)MASTER_PER_LINE / MAIN_DIV);
    if (f > 1) f = 1;
    int h;
    if (h40(m)) { h = (int)(f * 210); if (h > 0xB6) h += 0xE4 - 0xB7; }
    else { h = (int)(f * 171); if (h > 0x93) h += 0xE9 - 0x94; }
    int v = m->line;
    if (!m->pal) { if (v > 0xEA) v -= 6; }
    else if (v > 0x102) v -= 0x39;
    return (uint16_t)((v & 0xFF) << 8 | (h & 0xFF));
}

static uint16_t status_read(md *m) {
    m->cmd_pending = 0;
    unsigned long in_line = m->cpu.cyc - m->line_start;
    double f = (double)in_line / ((double)MASTER_PER_LINE / MAIN_DIV);
    int hblank = f > 0.82 || f < 0.04;
    int vb = m->vblank || !(m->reg[1] & 0x40);
    return (uint16_t)(0x3400 | 0x0200 | (m->vint_pending ? 0x80 : 0) | (vb ? 8 : 0) | (hblank ? 4 : 0) | (m->pal ? 1 : 0));
}

static uint16_t vdp_read(md *m, uint32_t a) {
    switch (a & 0x1C) {
    case 0x00: return data_read(m);
    case 0x04: return status_read(m);
    case 0x08: case 0x0C: return hv_counter(m);
    }
    return 0xFFFF;
}

static void vdp_write16(md *m, uint32_t a, uint16_t v) {
    switch (a & 0x1C) {
    case 0x00: data_write(m, v); break;
    case 0x04: ctrl_write(m, v); break;
    case 0x10: case 0x14:
        sound_catch_up(m, m->cpu.cyc);
        pg_sn76489_write(&m->psg, (uint8_t)v);
        break;
    }
}

static void vdp_write8(md *m, uint32_t a, uint8_t v) {
    if ((a & 0x1C) >= 0x10) {
        if (a & 1) vdp_write16(m, a & ~1u, v);
        return;
    }
    vdp_write16(m, a & ~1u, (uint16_t)(v << 8 | v));
}

// ---------------------------------------------------------------------------
// Rendering

static uint32_t cram_rgb[3][512];  // normal, shadow, highlight, by 9-bit colour

static void init_colours(void) {
    static const int lv[8] = {0, 52, 87, 116, 144, 172, 206, 255};
    static const int sh[8] = {0, 29, 52, 70, 87, 101, 116, 130};
    static const int hi[8] = {130, 144, 158, 172, 187, 206, 228, 255};
    for (int c = 0; c < 512; c++) {
        int r = c & 7, g = (c >> 3) & 7, b = (c >> 6) & 7;
        cram_rgb[0][c] = 0xFF000000u | (uint32_t)lv[r] << 16 | (uint32_t)lv[g] << 8 | (uint32_t)lv[b];
        cram_rgb[1][c] = 0xFF000000u | (uint32_t)sh[r] << 16 | (uint32_t)sh[g] << 8 | (uint32_t)sh[b];
        cram_rgb[2][c] = 0xFF000000u | (uint32_t)hi[r] << 16 | (uint32_t)hi[g] << 8 | (uint32_t)hi[b];
    }
}

static int cram9(md *m, int idx) {
    uint16_t c = m->cram[idx & 63];
    return ((c >> 1) & 7) | ((c >> 5) & 7) << 3 | ((c >> 9) & 7) << 6;
}

// pixel of a name table entry at (px, py) inside the tile, 0 if transparent
static int tile_pixel(md *m, uint16_t e, int px, int py) {
    if (e & 0x1000) py = 7 - py;
    if (e & 0x0800) px = 7 - px;
    uint32_t a = ((uint32_t)(e & 0x7FF) * 32 + (uint32_t)py * 4 + (uint32_t)(px >> 1)) & 0xFFFF;
    uint8_t b = m->vram[a];
    return (px & 1) ? b & 15 : b >> 4;
}

static uint16_t vram16(md *m, uint32_t a) { a &= 0xFFFE; return (uint16_t)(m->vram[a] << 8 | m->vram[a + 1]); }

// Each layer pixel: bits 0-5 colour (0 = transparent in bits 0-3), bit 6 priority.
static void render_line(md *m, int line) {
    int width = h40(m) ? 320 : 256;
    uint32_t *out = m->frame + (size_t)line * MD_W;
    int bg = m->reg[7] & 0x3F;
    if (!(m->reg[1] & 0x40)) {
        uint32_t c = cram_rgb[0][cram9(m, bg)];
        for (int x = 0; x < MD_W; x++) out[x] = c;
        return;
    }
    static const int sizes[4] = {32, 64, 32, 128};
    int hw = sizes[m->reg[0x10] & 3], vh = sizes[(m->reg[0x10] >> 4) & 3];
    if (hw == 128 && vh > 32) vh = 32;
    if (hw == 64 && vh == 128) vh = 64;
    uint32_t base_a = (uint32_t)(m->reg[2] & 0x38) << 10;
    uint32_t base_b = (uint32_t)(m->reg[4] & 0x07) << 13;
    uint32_t base_w = h40(m) ? (uint32_t)(m->reg[3] & 0x3C) << 10 : (uint32_t)(m->reg[3] & 0x3E) << 10;
    uint32_t hs_base = (uint32_t)(m->reg[0x0D] & 0x3F) << 10;
    int hmode = m->reg[0x0B] & 3;
    uint32_t hs_off = hmode == 0 ? 0 : hmode == 2 ? (uint32_t)(line & ~7) * 4 : hmode == 3 ? (uint32_t)line * 4 : (uint32_t)(line & 7) * 4;
    int hs_a = vram16(m, hs_base + hs_off) & 0x3FF, hs_b = vram16(m, hs_base + hs_off + 2) & 0x3FF;
    int vcol = m->reg[0x0B] & 4;

    // window area on this line
    int wx0 = 0, wx1 = 0;
    {
        int vp = (m->reg[0x12] & 0x1F) * 8, down = m->reg[0x12] & 0x80;
        int hp = (m->reg[0x11] & 0x1F) * 16, right = m->reg[0x11] & 0x80;
        if (down ? line >= vp : line < vp) { wx0 = 0; wx1 = width; }
        else if (right) { wx0 = hp < width ? hp : width; wx1 = width; }
        else { wx0 = 0; wx1 = hp < width ? hp : width; }
    }
    int ww = h40(m) ? 64 : 32;

    static uint8_t la[320], lb[320], ls[320 + 64];
    for (int x = 0; x < width; x++) {
        int c = x >> 4;
        int vs_a = (vcol ? m->vsram[(c * 2) % 40] : m->vsram[0]) & 0x3FF;
        int vs_b = (vcol ? m->vsram[(c * 2 + 1) % 40] : m->vsram[1]) & 0x3FF;
        // plane B
        {
            int px = (x - hs_b) & (hw * 8 - 1), py = (line + vs_b) & (vh * 8 - 1);
            uint16_t e = vram16(m, base_b + (uint32_t)((py >> 3) * hw + (px >> 3)) * 2);
            int p = tile_pixel(m, e, px & 7, py & 7);
            lb[x] = (uint8_t)((p ? ((e >> 9) & 0x30) | p : 0) | ((e & 0x8000) ? 0x40 : 0));
        }
        if (x >= wx0 && x < wx1) {
            uint16_t e = vram16(m, base_w + (uint32_t)((line >> 3) * ww + (x >> 3)) * 2);
            int p = tile_pixel(m, e, x & 7, line & 7);
            la[x] = (uint8_t)((p ? ((e >> 9) & 0x30) | p : 0) | ((e & 0x8000) ? 0x40 : 0));
        } else {
            int px = (x - hs_a) & (hw * 8 - 1), py = (line + vs_a) & (vh * 8 - 1);
            uint16_t e = vram16(m, base_a + (uint32_t)((py >> 3) * hw + (px >> 3)) * 2);
            int p = tile_pixel(m, e, px & 7, py & 7);
            la[x] = (uint8_t)((p ? ((e >> 9) & 0x30) | p : 0) | ((e & 0x8000) ? 0x40 : 0));
        }
    }

    // sprites: follow the link list, first ones on top
    memset(ls, 0, sizeof ls);
    {
        uint32_t sbase = h40(m) ? (uint32_t)(m->reg[5] & 0x7E) << 9 : (uint32_t)(m->reg[5] & 0x7F) << 9;
        int max_total = h40(m) ? 80 : 64, max_line = h40(m) ? 20 : 16, max_px = width;
        int n = 0, on_line = 0, seen_visible = 0, idx = 0;
        while (n++ < max_total) {
            uint16_t w0 = m->sat_cache[idx * 4], w1 = m->sat_cache[idx * 4 + 1];
            int y = (w0 & 0x1FF) - 128;
            int hc = ((w1 >> 8) & 3) + 1, wc = ((w1 >> 10) & 3) + 1;
            int link = w1 & 0x7F;
            if (line >= y && line < y + hc * 8) {
                if (++on_line > max_line) break;
                uint16_t w2 = vram16(m, sbase + (uint32_t)idx * 8 + 4), w3 = vram16(m, sbase + (uint32_t)idx * 8 + 6);
                int sx = (w3 & 0x1FF);
                if (sx == 0) { if (seen_visible) break; }
                else seen_visible = 1;
                sx -= 128;
                int row = line - y;
                if (w2 & 0x1000) row = hc * 8 - 1 - row;
                int pal = (w2 >> 9) & 0x30, pri = (w2 & 0x8000) ? 0x40 : 0;
                for (int cx = 0; cx < wc && max_px > 0; cx++) {
                    int col = (w2 & 0x0800) ? wc - 1 - cx : cx;
                    uint32_t tile = ((uint32_t)(w2 & 0x7FF) + (uint32_t)(col * hc + (row >> 3))) & 0x7FF;
                    for (int px = 0; px < 8 && max_px > 0; px++, max_px--) {
                        int x = sx + cx * 8 + px;
                        if (x < 0 || x >= width) continue;
                        int tx = (w2 & 0x0800) ? 7 - px : px;
                        uint8_t b = m->vram[(tile * 32 + (uint32_t)(row & 7) * 4 + (uint32_t)(tx >> 1)) & 0xFFFF];
                        int p = (tx & 1) ? b & 15 : b >> 4;
                        if (p && !(ls[x] & 15)) ls[x] = (uint8_t)(pal | p | pri);
                    }
                }
            }
            if (!link || link >= max_total) break;
            idx = link;
        }
    }

    int sh = m->reg[0x0C] & 0x08;
    int blank_left = m->reg[0] & 0x20;
    static uint32_t row[320];
    for (int x = 0; x < width; x++) {
        int a = la[x], b = lb[x], s = ls[x];
        int col = bg, mode = 0;  // 0 normal, 1 shadow, 2 highlight
        // back to front: B low, A low, S low, B high, A high, S high
        int bp = b & 0x40, ap = a & 0x40, sp = s & 0x40;
        int cand[6] = {(!bp && (b & 15)) ? b : -1, (!ap && (a & 15)) ? a : -1, (!sp && (s & 15)) ? s : -1,
                       (bp && (b & 15)) ? b : -1, (ap && (a & 15)) ? a : -1, (sp && (s & 15)) ? s : -1};
        int top = -1;
        for (int i = 5; i >= 0; i--) if (cand[i] >= 0) { top = i; break; }
        if (sh) {
            mode = (bp || ap) ? 0 : 1;
            int scol = s & 0x3F;
            if ((s & 15) && (scol == 0x3E || scol == 0x3F)) {
                // sprite operators: find what lies under the sprite
                int under = -1;
                for (int i = 5; i >= 0; i--) if (i != 2 && i != 5 && cand[i] >= 0) { under = i; break; }
                col = under >= 0 ? cand[under] & 0x3F : bg;
                if (scol == 0x3E) mode = mode == 1 ? 0 : 2;
                else mode = 1;
            } else {
                if (top >= 0) col = cand[top] & 0x3F;
                if (top == 5 || top == 2) {
                    if (sp) mode = 0;
                    if ((s & 15) == 14) mode = 0;  // colour 14 of any palette shows at normal brightness
                }
            }
        } else if (top >= 0) {
            col = cand[top] & 0x3F;
        }
        if (blank_left && x < 8) { col = bg; mode = 0; }
        row[x] = cram_rgb[mode][cram9(m, col)];
    }
    if (width == 320) memcpy(out, row, sizeof(uint32_t) * 320);
    else for (int x = 0; x < MD_W; x++) out[x] = row[x * 256 / 320];
}

// ---------------------------------------------------------------------------
// I/O ports

static uint8_t pad_read(md *m, int port) {
    uint8_t th = (m->pad_data[port] & m->pad_ctrl[port]) & 0x40;
    if (!(m->pad_ctrl[port] & 0x40)) th = 0x40;  // TH as input floats high
    uint8_t in = 0x7F;
    if (port < 2) {
        uint32_t p = m->pads[port];
        if (th) {
            in = 0x40 | 0x3F;
            if (p & MD_UP) in &= (uint8_t)~0x01;
            if (p & MD_DOWN) in &= (uint8_t)~0x02;
            if (p & MD_LEFT) in &= (uint8_t)~0x04;
            if (p & MD_RIGHT) in &= (uint8_t)~0x08;
            if (p & MD_B) in &= (uint8_t)~0x10;
            if (p & MD_C) in &= (uint8_t)~0x20;
        } else {
            in = 0x33;
            if (p & MD_UP) in &= (uint8_t)~0x01;
            if (p & MD_DOWN) in &= (uint8_t)~0x02;
            if (p & MD_A) in &= (uint8_t)~0x10;
            if (p & MD_START) in &= (uint8_t)~0x20;
        }
    }
    uint8_t ctrl = m->pad_ctrl[port] & 0x7F;
    return (uint8_t)((m->pad_data[port] & ctrl) | (in & ~ctrl & 0x7F) | (m->pad_data[port] & 0x80));
}

static uint8_t io_read8(md *m, uint32_t a) {
    switch (a & 0x1F) {
    case 0x01: return (uint8_t)((m->overseas ? 0x80 : 0) | (m->pal ? 0x40 : 0) | 0x20);
    case 0x03: return pad_read(m, 0);
    case 0x05: return pad_read(m, 1);
    case 0x07: return pad_read(m, 2);
    case 0x09: return m->pad_ctrl[0];
    case 0x0B: return m->pad_ctrl[1];
    case 0x0D: return m->pad_ctrl[2];
    case 0x0F: case 0x15: case 0x1B: return 0xFF;
    }
    return 0;
}

static void io_write8(md *m, uint32_t a, uint8_t v) {
    switch (a & 0x1F) {
    case 0x03: m->pad_data[0] = v; break;
    case 0x05: m->pad_data[1] = v; break;
    case 0x07: m->pad_data[2] = v; break;
    case 0x09: m->pad_ctrl[0] = v; break;
    case 0x0B: m->pad_ctrl[1] = v; break;
    case 0x0D: m->pad_ctrl[2] = v; break;
    }
}

// ---------------------------------------------------------------------------
// Z80 side

static int z80_running(md *m) { return !m->z80_reset && !m->z80_busreq; }

static uint8_t bus_read8(md *m, uint32_t a);
static void bus_write8(md *m, uint32_t a, uint8_t v);

static uint8_t ym_read(md *m, int off, unsigned long when) {
    sound_catch_up(m, when);
    return pg_ym2612_read(m->ym, off);
}
static void ym_write(md *m, int off, uint8_t v, unsigned long when) {
    sound_catch_up(m, when);
    pg_ym2612_write(m->ym, off, v);
}

static uint8_t snd_read(void *u, uint16_t a) {
    md *m = (md *)u;
    if (a < 0x4000) return m->zram[a & 0x1FFF];
    if (a < 0x6000) return ym_read(m, a & 3, z80_now(m));
    if (a >= 0x7F00 && a < 0x7F20) {
        uint16_t v = vdp_read(m, a & 0x1E);
        return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8);
    }
    if (a >= 0x8000) {
        uint32_t ta = m->z80_bank | (a & 0x7FFF);
        if (ta >= 0xA00000 && ta < 0xA10000) return 0xFF;  // the Z80 can't reach its own bus this way
        return bus_read8(m, ta);
    }
    return 0xFF;
}

static void snd_write(void *u, uint16_t a, uint8_t v) {
    md *m = (md *)u;
    if (a < 0x4000) { m->zram[a & 0x1FFF] = v; return; }
    if (a < 0x6000) { ym_write(m, a & 3, v, z80_now(m)); return; }
    if (a < 0x6100) { m->z80_bank = ((m->z80_bank >> 1) | (uint32_t)(v & 1) << 23) & 0xFF8000; return; }
    if (a >= 0x7F00 && a < 0x7F20) {
        if ((a & 0x1C) >= 0x10 && (a & 1)) { sound_catch_up(m, z80_now(m)); pg_sn76489_write(&m->psg, v); }
        return;
    }
    if (a >= 0x8000) {
        uint32_t ta = m->z80_bank | (a & 0x7FFF);
        if (ta >= 0xA00000 && ta < 0xA10000) return;
        bus_write8(m, ta, v);
    }
}

static uint8_t snd_port_in(z80 *z, uint8_t p) { (void)z; (void)p; return 0xFF; }
static void snd_port_out(z80 *z, uint8_t p, uint8_t v) { (void)z; (void)p; (void)v; }

static void z80_restart(md *m) {
    z80 *s = &m->snd;
    unsigned long cyc = s->cyc;
    memset(s, 0, sizeof *s);
    z80_init(s);
    s->read_byte = snd_read;
    s->write_byte = snd_write;
    s->port_in = snd_port_in;
    s->port_out = snd_port_out;
    s->userdata = m;
    s->int_data = 0xFF;
    s->cyc = cyc;
}

// ---------------------------------------------------------------------------
// 68000 memory map

static uint8_t bus_read8(md *m, uint32_t a) {
    a &= 0xFFFFFF;
    if (m->ext && (a < 0x400000 || (a & 0xFFFF00) == 0xA12000)) {
        uint16_t v;
        if (m->ext_read(m->ext, a, 1, &v)) return (uint8_t)v;
    }
    if (a < 0x400000) return a < m->rom_size ? m->rom[a] : 0xFF;
    if (a >= 0xE00000) return m->ram[a & 0xFFFF];
    if (a >= 0xC00000) {
        if (a > 0xC0001F && (a & 0xE700E0) != 0xC00000) return 0xFF;
        uint16_t v = vdp_read(m, a & 0x1E);
        return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8);
    }
    if (a >= 0xA00000 && a < 0xA10000) {
        if (z80_running(m)) return 0xFF;
        uint32_t z = a & 0x7FFF;
        if (z < 0x4000) return m->zram[z & 0x1FFF];
        if (z < 0x6000) return ym_read(m, z & 3, m->cpu.cyc);
        return 0xFF;
    }
    if (a >= 0xA10000 && a < 0xA10020) return io_read8(m, a);
    if ((a & ~1u) == 0xA11100) return (a & 1) ? 0 : (uint8_t)((m->z80_busreq && !m->z80_reset) ? 0x00 : 0x01);
    return 0xFF;
}

static uint16_t bus_read16(md *m, uint32_t a) {
    a &= 0xFFFFFE;
    if (m->ext && (a < 0x400000 || (a & 0xFFFF00) == 0xA12000)) {
        uint16_t v;
        if (m->ext_read(m->ext, a, 2, &v)) return v;
    }
    if (a < 0x400000) return a < m->rom_size ? (uint16_t)(m->rom[a] << 8 | m->rom[a + 1]) : 0xFFFF;
    if (a >= 0xE00000) return (uint16_t)(m->ram[a & 0xFFFF] << 8 | m->ram[(a & 0xFFFF) + 1]);
    if (a >= 0xC00000) {
        if (a > 0xC0001F && (a & 0xE700E0) != 0xC00000) return 0xFFFF;
        return vdp_read(m, a & 0x1E);
    }
    if (a >= 0xA00000 && a < 0xA10000) { uint8_t b = bus_read8(m, a); return (uint16_t)(b << 8 | b); }
    if (a >= 0xA10000 && a < 0xA10020) { uint8_t b = io_read8(m, a | 1); return (uint16_t)(b << 8 | b); }
    if (a == 0xA11100) return (m->z80_busreq && !m->z80_reset) ? 0x0000 : 0x0100;
    return 0xFFFF;
}

static void set_busreq(md *m, int on) { m->z80_busreq = on; }
static void set_z80_reset(md *m, int on) {
    if (on && !m->z80_reset) {
        sound_catch_up(m, m->cpu.cyc);
        pg_ym2612_reset(m->ym);
    }
    if (!on && m->z80_reset) z80_restart(m);
    m->z80_reset = on;
}

static void bus_write8(md *m, uint32_t a, uint8_t v) {
    a &= 0xFFFFFF;
    if (m->ext && (a < 0x400000 || (a & 0xFFFF00) == 0xA12000) && m->ext_write(m->ext, a, 1, v)) return;
    if (a >= 0xE00000) {
        m->ram[a & 0xFFFF] = v;
        if (m->ext_watch_ram) m->ext_ram_written(m->ext, a & 0xFFFF);
        return;
    }
    if (a >= 0xC00000) {
        if (a > 0xC0001F && (a & 0xE700E0) != 0xC00000) return;
        vdp_write8(m, a & 0x1F, v);
        return;
    }
    if (a >= 0xA00000 && a < 0xA10000) {
        if (z80_running(m)) return;
        uint32_t z = a & 0x7FFF;
        if (z < 0x4000) m->zram[z & 0x1FFF] = v;
        else if (z < 0x6000) ym_write(m, z & 3, v, m->cpu.cyc);
        else if (z < 0x6100) m->z80_bank = ((m->z80_bank >> 1) | (uint32_t)(v & 1) << 23) & 0xFF8000;
        else if (z >= 0x7F00) { if ((z & 0x1C) >= 0x10 && (z & 1)) pg_sn76489_write(&m->psg, v); }
        return;
    }
    if (a >= 0xA10000 && a < 0xA10020) { io_write8(m, a, v); return; }
    if (a == 0xA11100) { set_busreq(m, v & 1); return; }
    if (a == 0xA11200) { set_z80_reset(m, !(v & 1)); return; }
}

static void bus_write16(md *m, uint32_t a, uint16_t v) {
    a &= 0xFFFFFE;
    if (m->ext && (a < 0x400000 || (a & 0xFFFF00) == 0xA12000) && m->ext_write(m->ext, a, 2, v)) return;
    if (a >= 0xE00000) {
        m->ram[a & 0xFFFF] = (uint8_t)(v >> 8);
        m->ram[(a & 0xFFFF) + 1] = (uint8_t)v;
        if (m->ext_watch_ram) { m->ext_ram_written(m->ext, a & 0xFFFF); m->ext_ram_written(m->ext, (a & 0xFFFF) + 1); }
        return;
    }
    if (a >= 0xC00000) {
        if (a > 0xC0001F && (a & 0xE700E0) != 0xC00000) return;
        vdp_write16(m, a & 0x1E, v);
        return;
    }
    if (a >= 0xA00000 && a < 0xA10000) { bus_write8(m, a, (uint8_t)(v >> 8)); return; }
    if (a >= 0xA10000 && a < 0xA10020) { io_write8(m, a | 1, (uint8_t)v); return; }
    if (a == 0xA11100) { set_busreq(m, (v >> 8) & 1); return; }
    if (a == 0xA11200) { set_z80_reset(m, !((v >> 8) & 1)); return; }
}

static uint8_t main_read8(void *u, uint32_t a) { return bus_read8((md *)u, a); }
static uint16_t main_read16(void *u, uint32_t a) { return bus_read16((md *)u, a); }
static void main_write8(void *u, uint32_t a, uint8_t v) { bus_write8((md *)u, a, v); }
static void main_write16(void *u, uint32_t a, uint16_t v) { bus_write16((md *)u, a, v); }

// ---------------------------------------------------------------------------
// Interrupts: taking one acknowledges it at the VDP

static void take_interrupts(m68k *z) {
    md *m = (md *)z->userdata;
    int lvl = z->irq_level;
    if (lvl > 0 && (lvl == 7 || lvl > ((z->sr >> 8) & 7))) {
        m68k_take_interrupts(z);
        z->stopped = 0;
        if (lvl == 6) m->vint_pending = 0;
        else if (lvl == 4) m->hint_pending = 0;
        update_irq(m);
    }
}

static void md_step(m68k *z) {
    take_interrupts(z);
    if (z->stopped) { z->cyc += 4; return; }
    m68k_exec(z);
}

void md_cpu_step(m68k *z) { md_step(z); }
void md_cpu_take_interrupts(m68k *z) { take_interrupts(z); }

static void hook_fallback(m68k *z) {
    md *m = (md *)z->userdata;
    if (!z->stopped) {
        m->interp_steps++;
        uint32_t pc = z->pc;
        if (pc < m->rom_size && !(pc & 1)) m->missed[pc >> 4] |= (uint8_t)(1 << ((pc >> 1) & 7));
    }
    md_step(z);
}
static int hook_bank(m68k *z) { (void)z; return 0; }

static int fetch16(void *user, uint32_t a) {
    md *m = (md *)user;
    if (a >= m->rom_size || (a & 1)) return -1;
    return m->rom[a] << 8 | m->rom[a + 1];
}

// ---------------------------------------------------------------------------

md *md_create(const uint8_t *image, int size, const char **error) {
    static int colours_done;
    if (!colours_done) { init_colours(); colours_done = 1; }
    if (size < 0x200) { *error = "The file is too small for a Mega Drive cartridge"; return NULL; }
    const uint8_t *img = image;
    uint8_t *deint = NULL;
    // interleaved .smd: 512-byte header, 16 KB blocks with odd bytes first
    if (size % 0x4000 == 0x200 && image[8] == 0xAA && image[9] == 0xBB) {
        int body = size - 0x200;
        deint = (uint8_t *)malloc((size_t)body);
        if (!deint) { *error = "Out of memory"; return NULL; }
        for (int b = 0; b < body; b += 0x4000)
            for (int i = 0; i < 0x2000; i++) {
                deint[b + i * 2 + 1] = image[0x200 + b + i];
                deint[b + i * 2] = image[0x200 + b + 0x2000 + i];
            }
        img = deint;
        size = body;
    }
    if (size > 0x400000) { free(deint); *error = "Cartridges over 4 MB need a mapper this board doesn't have"; return NULL; }
    if (memcmp(img + 0x100, "SEGA", 4) && memcmp(img + 0x101, "SEGA", 4)) {
        free(deint);
        *error = "No SEGA header at 0x100: not a Mega Drive cartridge";
        return NULL;
    }
    md *m = (md *)calloc(1, sizeof *m);
    if (!m) { free(deint); *error = "Out of memory"; return NULL; }
    uint32_t pow2 = 0x20000;
    while (pow2 < (uint32_t)size) pow2 <<= 1;
    m->rom = (uint8_t *)calloc(pow2, 1);
    m->missed = (uint8_t *)calloc(pow2 / 16, 1);
    m->ym = pg_ym2612_create();
    m->frame = (uint32_t *)calloc((size_t)MD_W * MD_H, sizeof(uint32_t));
    if (!m->rom || !m->missed || !m->ym || !m->frame) { free(deint); md_destroy(m); *error = "Out of memory"; return NULL; }
    memcpy(m->rom, img, (size_t)size);
    for (uint32_t o = (uint32_t)size; o < pow2; o++) m->rom[o] = m->rom[o % (uint32_t)size];
    m->rom_size = pow2;
    m->rom_len = (uint32_t)size;
    free(deint);
    // region from the header: Japanese-only cartridges get a Japanese console
    char reg[4] = {0};
    memcpy(reg, m->rom + 0x1F0, 3);
    int j = strchr(reg, 'J') != NULL, u = strchr(reg, 'U') != NULL, e = strchr(reg, 'E') != NULL;
    m->overseas = !(j && !u && !e);
    m->pal = e && !u && !j;
    return m;
}

void md_destroy(md *m) {
    if (!m) return;
    pg_native_free(&m->native);
    if (m->ym) pg_ym2612_destroy(m->ym);
    free(m->rom);
    free(m->missed);
    free(m->frame);
    free(m);
}

const uint8_t *md_rom(md *m, uint32_t *len) { *len = m->rom_len; return m->rom; }

void md_reset(md *m) {
    memset(m->ram, 0, sizeof m->ram);
    memset(m->zram, 0, sizeof m->zram);
    memset(m->vram, 0, sizeof m->vram);
    memset(m->cram, 0, sizeof m->cram);
    memset(m->vsram, 0, sizeof m->vsram);
    memset(m->reg, 0, sizeof m->reg);
    memset(m->sat_cache, 0, sizeof m->sat_cache);
    m->cmd_pending = m->fill_pending = 0;
    m->code = 0;
    m->addr = 0;
    m->vint_pending = m->hint_pending = 0;
    m->hint_counter = 0;
    m->line = 0;
    m->vblank = 0;
    m->line_start = 0;
    memset(m->pad_data, 0x7F, sizeof m->pad_data);
    memset(m->pad_ctrl, 0, sizeof m->pad_ctrl);
    m->z80_busreq = 0;
    m->z80_reset = 1;
    m->z80_bank = 0;
    m->frames = 0;

    m68k *c = &m->cpu;
    memset(c, 0, sizeof *c);
    c->userdata = m;
    c->read8 = main_read8;
    c->read16 = main_read16;
    c->write8 = main_write8;
    c->write16 = main_write16;
    m68k_reset(c);
    memset(&m->snd, 0, sizeof m->snd);
    z80_restart(m);

    pg_ym2612_reset(m->ym);
    pg_sn76489_init_sega(&m->psg);
    m->ym_clocked = 0;
    m->ym_next = m->psg_next = m->out_next = 0;
    m->ym_prev = m->ym_cur = m->psg_cur = 0;
    m->dc_in = m->dc_out = 0;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int md_recompile(md *m, const uint32_t *extra, int extra_count, int check_each_insn) {
    pg_native_free(&m->native);
    m->native_ok = 0;
    int n = extra_count > 0 ? extra_count : 0;
    uint32_t *entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(256 + n));
    if (!entries) { snprintf(m->status, sizeof m->status, "Out of memory"); return 0; }
    int en = 0;
    for (int v = 1; v < 64; v++) {
        uint32_t a = (uint32_t)m->rom[v * 4] << 24 | (uint32_t)m->rom[v * 4 + 1] << 16 |
                     (uint32_t)m->rom[v * 4 + 2] << 8 | m->rom[v * 4 + 3];
        a &= 0xFFFFFF;
        if (a < m->rom_size && !(a & 1) && a >= 0x200) entries[en++] = a;
    }
    for (int i = 0; i < n; i++) if (extra[i] < m->rom_size) entries[en++] = extra[i];

    double t0 = now_ms();
    pg_m68k_config mc;
    memset(&mc, 0, sizeof mc);
    mc.fetch16 = fetch16;
    mc.user = m;
    mc.entries = entries;
    mc.entry_count = en;
    mc.check_every_instruction = check_each_insn;
    pg_recomp_result res;
    int rc = pg_m68k_recompile(&mc, &res);
    free(entries);
    double t1 = now_ms();
    if (rc) { snprintf(m->status, sizeof m->status, "Recompiler failed; using the interpreter"); return 0; }
    pg_native_hooks hooks = {(void *)hook_fallback, (void *)hook_bank, (void *)take_interrupts};
    rc = pg_native_build(&m->native, pg_m68krt_text, pg_m68k_prelude, res.source, &hooks);
    m->translated = res.instructions;
    free(res.source);
    double t2 = now_ms();
    if (rc) { snprintf(m->status, sizeof m->status, "Native build failed, using the interpreter: %s", m->native.error); return 0; }
    m->native_ok = 1;
    snprintf(m->status, sizeof m->status, "Recompiled %d 68000 instructions (%.0f ms) and compiled them (%.0f ms)",
             m->translated, t1 - t0, t2 - t1);
    return 1;
}

void md_set_pads(md *m, uint32_t pad1, uint32_t pad2) {
    uint32_t *p[2] = {&pad1, &pad2};
    for (int i = 0; i < 2; i++) {
        if ((*p[i] & (MD_LEFT | MD_RIGHT)) == (MD_LEFT | MD_RIGHT)) *p[i] &= ~(uint32_t)(MD_LEFT | MD_RIGHT);
        if ((*p[i] & (MD_UP | MD_DOWN)) == (MD_UP | MD_DOWN)) *p[i] &= ~(uint32_t)(MD_UP | MD_DOWN);
    }
    m->pads[0] = pad1;
    m->pads[1] = pad2;
}

static void run_main(md *m, unsigned long until) {
    m68k *z = &m->cpu;
    if (m->native_ok) ((m68k_run_fn)m->native.run)(z, until);
    else if (m->ext_cpu_step) while (z->cyc < until) m->ext_cpu_step(z);
    else while (z->cyc < until) md_step(z);
}

static void run_z80(md *m, unsigned long until) {
    z80 *z = &m->snd;
    if (!z80_running(m)) { z->cyc = until; return; }
    if (z->cyc < until && (z->nmi_pending || (z->int_pending && z->iff1))) z80_take_interrupts(z);
    while (z->cyc < until) z80_step(z);
}

int md_run_frame(md *m, uint32_t *pixels, int16_t *audio) {
    m->sample_count = 0;
    int lines = lines_per_frame(m);
    unsigned long base = m->cpu.cyc;
    unsigned long zbase = m->snd.cyc;
    m->frame_base = base;
    m->z80_frame_base = zbase;
    for (int line = 0; line < lines; line++) {
        m->line = line;
        m->line_start = base + line_cycles(line);
        if (line == 0) { m->vblank = 0; }
        if (line < MD_H) render_line(m, line);
        if (line <= MD_H) {
            if (--m->hint_counter < 0) {
                m->hint_counter = m->reg[0x0A];
                m->hint_pending = 1;
            }
        } else {
            m->hint_counter = m->reg[0x0A];
        }
        if (line == MD_H) {
            m->vblank = 1;
            m->vint_pending = 1;
            m->snd.int_pending = 1;
        } else if (line == MD_H + 1) {
            m->snd.int_pending = 0;
        }
        update_irq(m);
        unsigned long end = base + line_cycles(line + 1);
        run_main(m, end);
        if (m->ext) m->ext_line(m->ext, line, end);
        run_z80(m, zbase + (unsigned long)(line + 1) * MASTER_PER_LINE / Z80_DIV);
        sound_catch_up(m, m->cpu.cyc < end ? m->cpu.cyc : end);
    }
    sound_catch_up(m, base + line_cycles(lines));
    if (m->ext) m->ext_audio(m->ext, m->samples, m->sample_count);
    m->frames++;
    memcpy(pixels, m->frame, sizeof(uint32_t) * MD_W * MD_H);
    memcpy(audio, m->samples, sizeof(int16_t) * (size_t)m->sample_count);
    return m->sample_count;
}

int md_take_missed(md *m, uint32_t *out, int max) {
    int c = 0;
    for (uint32_t a = 0; a < m->rom_size && c < max; a += 2)
        if (m->missed[a >> 4] & (1 << ((a >> 1) & 7))) out[c++] = a;
    return c;
}

uint8_t md_peek(md *m, uint32_t a) { return a >= 0xE00000 && a <= 0xFFFFFF ? m->ram[a & 0xFFFF] : 0; }
