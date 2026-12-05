// WWF WrestleFest board. See wwfwfest.h.
#define _POSIX_C_SOURCE 200809L
#include "wwfwfest.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/m68krecomp.h"
#include "../recomp/z80native.h"
#include "../recomp/z80recomp.h"

#define LINES 272
#define CYCLES_PER_LINE 768                 // 12 MHz, 448 pixels at 7 MHz
#define CYCLES_PER_FRAME (LINES * CYCLES_PER_LINE)
#define Z80_HZ 3579545.0
#define MAIN_HZ 12000000.0
#define VIS_TOP 8                           // visible bitmap lines 8..247
#define YM_CLOCKS_PER_SAMPLE 64
#define OKI_PERIOD (Z80_HZ / 8000.0)        // 1.056 MHz / 132
#define OUT_PERIOD (Z80_HZ / WF_AUDIO_RATE)

typedef void (*m68k_run_fn)(m68k *z, unsigned long until);

extern const char pg_m68krt_text[];

// ---------------------------------------------------------------------------
// 68000 memory map

static uint16_t input_word(wwfwfest *w, int port) {
    uint32_t in = w->inputs;
    uint16_t v = 0xFFFF;
    switch (port) {
    case 0:
        if (in & WF_RIGHT) v &= (uint16_t)~0x01;
        if (in & WF_LEFT) v &= (uint16_t)~0x02;
        if (in & WF_UP) v &= (uint16_t)~0x04;
        if (in & WF_DOWN) v &= (uint16_t)~0x08;
        if (in & WF_B1) v &= (uint16_t)~0x10;
        if (in & WF_B2) v &= (uint16_t)~0x20;
        if (in & WF_START) v &= (uint16_t)~0x80;
        if (in & WF_COIN) v &= (uint16_t)~0x100;
        if (in & WF_SERVICE) v &= (uint16_t)~0x200;
        v = (uint16_t)((v & ~0x3000) | ((w->dsw2 >> 6) & 3) << 12);
        break;
    case 1: v = (uint16_t)((v & ~0x3F00) | (w->dsw2 & 0x3F) << 8); break;
    case 2: v = (uint16_t)((v & ~0x3F00) | (w->dsw1 & 0x3F) << 8); break;
    case 3:
        v = (uint16_t)((v & ~0x0300) | ((w->dsw1 >> 6) & 3) << 8);
        if (w->vblank) v &= (uint16_t)~0x0400;
        break;
    }
    return v;
}

static uint16_t pal_index(uint32_t a) {  // A5 and A6 are not connected
    uint32_t off = (a & 0xFFFF) >> 1;
    return (uint16_t)((off & 0x000F) | (off & 0x7FC0) >> 2);
}

static uint16_t main_read16(void *u, uint32_t a) {
    wwfwfest *w = (wwfwfest *)u;
    a &= 0xFFFFFE;
    if (a < 0x80000) return (uint16_t)(w->maincpu[a] << 8 | w->maincpu[a + 1]);
    if (a >= 0x1C0000 && a < 0x1C4000) return (uint16_t)(w->work_ram[a & 0x3FFF] << 8 | w->work_ram[(a & 0x3FFF) + 1]);
    if (a >= 0x080000 && a < 0x081000) return w->fg_ram[(a & 0xFFF) >> 1];
    if (a >= 0x082000 && a < 0x083000) return w->bg_ram[(a & 0xFFF) >> 1];
    if (a >= 0x0C0000 && a < 0x0C2000) return w->fg0_ram[(a & 0x1FFF) >> 1];
    if (a >= 0x0C2000 && a < 0x0C4000) return (uint16_t)(w->spr_ram[a & 0x1FFF] << 8 | w->spr_ram[(a & 0x1FFF) + 1]);
    if (a >= 0x180000 && a < 0x190000) return w->pal_ram[pal_index(a)];
    if (a >= 0x100000 && a < 0x100008) {
        switch ((a >> 1) & 7) {
        case 0: return w->fg_scrollx;
        case 1: return w->fg_scrolly;
        case 2: return w->bg_scrollx;
        case 3: return w->bg_scrolly;
        }
        return 0;
    }
    if (a >= 0x140020 && a < 0x140028) return input_word(w, (int)((a - 0x140020) >> 1));
    return 0;
}

static uint8_t main_read8(void *u, uint32_t a) {
    uint16_t v = main_read16(u, a & ~1u);
    return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8);
}

static void update_irq(wwfwfest *w) { w->cpu.irq_level = w->irq3 ? 3 : w->irq2 ? 2 : 0; }

static void io_write16(wwfwfest *w, uint32_t a, uint16_t v, int lo_only) {
    if (a >= 0x100000 && a < 0x100010) {
        switch ((a >> 1) & 7) {
        case 0: w->fg_scrollx = v; break;
        case 1: w->fg_scrolly = v; break;
        case 2: w->bg_scrollx = v; break;
        case 3: w->bg_scrolly = v; break;
        case 5: w->flip = v & 1; break;
        case 6: w->bg_tilebase = v & 0x1FF; break;
        }
        return;
    }
    switch (a) {
    case 0x140000: w->irq3 = 0; update_irq(w); break;
    case 0x140002: w->irq2 = 0; update_irq(w); break;
    case 0x140008: memcpy(w->spr_buf, w->spr_ram, sizeof w->spr_buf); break;
    case 0x14000C: w->soundlatch = (uint8_t)v; z80_gen_nmi(&w->snd); break;
    case 0x140010: w->pri = (uint8_t)v; break;
    }
    (void)lo_only;
}

static void main_write16(void *u, uint32_t a, uint16_t v) {
    wwfwfest *w = (wwfwfest *)u;
    a &= 0xFFFFFE;
    if (a >= 0x1C0000 && a < 0x1C4000) { w->work_ram[a & 0x3FFF] = (uint8_t)(v >> 8); w->work_ram[(a & 0x3FFF) + 1] = (uint8_t)v; return; }
    if (a >= 0x080000 && a < 0x081000) { w->fg_ram[(a & 0xFFF) >> 1] = v; return; }
    if (a >= 0x082000 && a < 0x083000) { w->bg_ram[(a & 0xFFF) >> 1] = v; return; }
    if (a >= 0x0C0000 && a < 0x0C2000) { w->fg0_ram[(a & 0x1FFF) >> 1] = (uint8_t)v; return; }
    if (a >= 0x0C2000 && a < 0x0C4000) { w->spr_ram[a & 0x1FFF] = (uint8_t)(v >> 8); w->spr_ram[(a & 0x1FFF) + 1] = (uint8_t)v; return; }
    if (a >= 0x180000 && a < 0x190000) { w->pal_ram[pal_index(a)] = v; return; }
    io_write16(w, a, v, 0);
}

static void main_write8(void *u, uint32_t a, uint8_t v) {
    wwfwfest *w = (wwfwfest *)u;
    uint32_t e = a & ~1u;
    if (e >= 0x1C0000 && e < 0x1C4000) { w->work_ram[a & 0x3FFF] = v; return; }
    if (e >= 0x0C2000 && e < 0x0C4000) { w->spr_ram[a & 0x1FFF] = v; return; }
    if (e >= 0x0C0000 && e < 0x0C2000) { w->fg0_ram[(a & 0x1FFF) >> 1] = v; return; }  // byte smearing: same cell
    if (e == 0x140010 && (a & 1)) { w->pri = v; return; }
    // the 68000 puts the byte on both halves of the bus
    uint16_t old = main_read16(u, e);
    uint16_t nv = (a & 1) ? (uint16_t)((old & 0xFF00) | v) : (uint16_t)((old & 0x00FF) | v << 8);
    if ((e >= 0x080000 && e < 0x083000) || (e >= 0x180000 && e < 0x190000)) { main_write16(u, e, nv); return; }
    io_write16(w, e, (uint16_t)(v << 8 | v), 1);
}

// ---------------------------------------------------------------------------
// Z80 memory map

static uint8_t snd_read(void *u, uint16_t a) {
    wwfwfest *w = (wwfwfest *)u;
    if (a < 0xC000) return w->audiocpu[a];
    if (a < 0xC800) return w->z80_ram[a & 0x7FF];
    if (a == 0xC800 || a == 0xC801) return pg_ym2151_read(w->ym, a & 1);
    if (a == 0xD800) return pg_oki_read(&w->oki);
    if (a == 0xE000) return w->soundlatch;
    return 0xFF;
}

static void snd_write(void *u, uint16_t a, uint8_t v) {
    wwfwfest *w = (wwfwfest *)u;
    if (a >= 0xC000 && a < 0xC800) w->z80_ram[a & 0x7FF] = v;
    else if (a == 0xC800 || a == 0xC801) {
        pg_ym2151_write(w->ym, a & 1, v);
        w->snd.int_pending = (uint8_t)pg_ym2151_irq(w->ym);
    } else if (a == 0xD800) pg_oki_write(&w->oki, v);
    else if (a == 0xE800) { w->oki.rom = w->oki_rom + (v & 1) * 0x40000; w->oki.rom_size = 0x40000; }
}

static uint8_t snd_port_in(z80 *z, uint8_t p) { (void)z; (void)p; return 0xFF; }
static void snd_port_out(z80 *z, uint8_t p, uint8_t v) { (void)z; (void)p; (void)v; }

// ---------------------------------------------------------------------------
// Graphics decode (layouts from the MAME driver)

static int bit_at(const uint8_t *base, uint32_t bitoff) { return (base[bitoff >> 3] >> (7 - (bitoff & 7))) & 1; }

static void decode_8x8(const uint8_t *src, uint8_t *dst, int count) {
    static const int planes[4] = {0, 2, 4, 6};
    static const int xo[8] = {1, 0, 65, 64, 129, 128, 193, 192};
    for (int t = 0; t < count; t++)
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++) {
                uint32_t off = (uint32_t)t * 256 + (uint32_t)y * 8 + (uint32_t)xo[x];
                int p = 0;
                for (int pl = 0; pl < 4; pl++) p = p << 1 | bit_at(src, (uint32_t)planes[pl] + off);
                dst[t * 64 + y * 8 + x] = (uint8_t)p;
            }
}

// background tiles: planes 8, 0, half+8, half+0; 64 bytes a tile
static void decode_tiles(const uint8_t *src, uint32_t region, uint8_t *dst, int count) {
    uint32_t half = region / 2 * 8;
    const uint32_t planes[4] = {8, 0, half + 8, half};
    for (int t = 0; t < count; t++)
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                uint32_t off = (uint32_t)t * 512 + (uint32_t)y * 16 + (uint32_t)(x < 8 ? x : 256 + x - 8);
                int p = 0;
                for (int pl = 0; pl < 4; pl++) p = p << 1 | bit_at(src, planes[pl] + off);
                dst[t * 256 + y * 16 + x] = (uint8_t)p;
            }
}

// sprites: four planes a quarter of the region apart; 32 bytes a tile
static void decode_sprites(const uint8_t *src, uint32_t region, uint8_t *dst, int count) {
    uint32_t q = region / 4;
    for (int t = 0; t < count; t++)
        for (int y = 0; y < 16; y++) {
            uint32_t base = (uint32_t)t * 32 + (uint32_t)y;
            for (int half = 0; half < 2; half++) {
                uint8_t b[4];
                for (int pl = 0; pl < 4; pl++) b[pl] = src[pl * q + base + half * 16];
                for (int x = 0; x < 8; x++) {
                    int p = 0;
                    for (int pl = 0; pl < 4; pl++) p = p << 1 | ((b[pl] >> (7 - x)) & 1);
                    dst[t * 256 + y * 16 + half * 8 + x] = (uint8_t)p;
                }
            }
        }
}

// ---------------------------------------------------------------------------
// Video: two 16x16 layers in an order set by the priority register, sprites,
// the text layer on top

static void draw_bg(wwfwfest *w, int y0, int y1, int opaque) {  // BG1: two bytes a tile
    int fgs = w->pri == 0x78 ? 0 : 1;
    int sx = (fgs ? w->fg_scrollx : w->bg_scrollx) & 511, sy = (fgs ? w->fg_scrolly : w->bg_scrolly) & 511;
    for (int y = y0; y <= y1; y++) {
        uint16_t *row = w->pens + (y - VIS_TOP) * WF_W;
        int ty = (y + sy) & 511;
        for (int x = 0; x < WF_W; x++) {
            int tx = (x + sx) & 511;
            uint16_t attr = w->bg_ram[(ty >> 4) * 32 + (tx >> 4)];
            int code = ((attr & 0x0FFF) | (w->bg_tilebase & 1) << 12) & 4095;
            uint8_t p = w->bg_gfx[code * 256 + (ty & 15) * 16 + (tx & 15)];
            if (p || opaque) row[x] = (uint16_t)(0x0C00 + ((attr >> 12) & 15) * 16 + p);
        }
    }
}

static void draw_fg(wwfwfest *w, int y0, int y1, int opaque) {  // BG0: four bytes a tile
    int fgs = w->pri == 0x78 ? 1 : 0;
    int sx = (fgs ? w->fg_scrollx : w->bg_scrollx) & 511, sy = (fgs ? w->fg_scrolly : w->bg_scrolly) & 511;
    for (int y = y0; y <= y1; y++) {
        uint16_t *row = w->pens + (y - VIS_TOP) * WF_W;
        int ty = (y + sy) & 511;
        for (int x = 0; x < WF_W; x++) {
            int tx = (x + sx) & 511;
            const uint16_t *t = w->fg_ram + ((ty >> 4) * 32 + (tx >> 4)) * 2;
            int code = (t[1] & 0x1FFF) & 4095;
            int px = tx & 15, py = ty & 15;
            if (t[0] & 0x40) px = 15 - px;
            if (t[0] & 0x80) py = 15 - py;
            uint8_t p = w->bg_gfx[code * 256 + py * 16 + px];
            if (p || opaque) row[x] = (uint16_t)(0x1000 + (t[0] & 15) * 16 + p);
        }
    }
}

static void draw_sprites(wwfwfest *w, int y0, int y1) {
    for (int off = 0; off < 0x2000; off += 16) {
        const uint8_t *s = w->spr_buf + off;
        int w0 = s[1], w1 = s[3], w2 = s[5], w3 = s[7], w4 = s[9], w5 = s[11];
        if (!(w1 & 1)) continue;
        int xpos = w5 | (w1 & 4) << 6;
        if (xpos > 512 - 16) xpos -= 512;
        int ypos = w0 | (w1 & 2) << 7;
        ypos = ((256 - ypos) & 0x1FF) - 16;
        int flipx = (w1 >> 4) & 1, flipy = (w1 >> 3) & 1;
        int chain = (w1 & 0xE0) >> 5;
        int bw = 0;
        while ((1 << bw) <= chain) bw++;
        int number = (w2 | w3 << 8) & ~((1 << bw) - 1);
        int colour = w4 & 15;
        if (w->flip) { flipy = !flipy; flipx = !flipx; ypos = 240 - ypos; xpos = 304 - xpos; }
        for (int c = 0; c <= chain; c++) {
            int dy;
            if (w->flip) dy = !flipy ? ypos + 16 * chain - 16 * c : ypos + 16 * c;
            else dy = flipy ? ypos - 16 * chain + 16 * c : ypos - 16 * c;
            if (dy + 15 < y0 || dy > y1) continue;
            const uint8_t *g = w->spr_gfx + (size_t)((number + c) & 32767) * 256;
            for (int yy = 0; yy < 16; yy++) {
                int y = dy + yy;
                if (y < y0 || y > y1) continue;
                int gy = flipy ? 15 - yy : yy;
                uint16_t *row = w->pens + (y - VIS_TOP) * WF_W;
                for (int xx = 0; xx < 16; xx++) {
                    int x = xpos + xx;
                    if (x < 0 || x >= WF_W) continue;
                    uint8_t p = g[gy * 16 + (flipx ? 15 - xx : xx)];
                    if (p) row[x] = (uint16_t)(0x400 + colour * 16 + p);
                }
            }
        }
    }
}

static void draw_band(wwfwfest *w, int y0, int y1) {
    if (y0 < VIS_TOP) y0 = VIS_TOP;
    if (y1 > VIS_TOP + WF_H - 1) y1 = VIS_TOP + WF_H - 1;
    if (y0 > y1) return;
    if (w->pri == 0x7B) { draw_fg(w, y0, y1, 1); draw_bg(w, y0, y1, 0); draw_sprites(w, y0, y1); }
    else if (w->pri == 0x7C) { draw_fg(w, y0, y1, 1); draw_sprites(w, y0, y1); draw_bg(w, y0, y1, 0); }
    else { draw_bg(w, y0, y1, 1); draw_fg(w, y0, y1, 0); draw_sprites(w, y0, y1); }
    for (int y = y0; y <= y1; y++) {
        uint16_t *row = w->pens + (y - VIS_TOP) * WF_W;
        int ty = y & 255;
        for (int x = 0; x < WF_W; x++) {
            const uint8_t *t = w->fg0_ram + ((ty >> 3) * 64 + (x >> 3)) * 2;
            int code = t[0] | (t[1] & 15) << 8;
            uint8_t p = w->txt_gfx[code * 64 + (ty & 7) * 8 + (x & 7)];
            if (p) row[x] = (uint16_t)(((t[1] >> 4) & 15) * 16 + p);
        }
    }
}

static void render_to(wwfwfest *w, int line) {
    if (line > w->rendered_to) draw_band(w, w->rendered_to, line - 1);
    if (line > w->rendered_to) w->rendered_to = line;
}

static void finish_picture(wwfwfest *w, uint32_t *pixels) {
    static uint32_t pal[8192];
    for (int i = 0; i < 8192; i++) {
        int v = w->pal_ram[i];
        int r = v & 15, g = (v >> 4) & 15, b = (v >> 8) & 15;
        pal[i] = 0xFF000000u | (uint32_t)(r * 17) << 16 | (uint32_t)(g * 17) << 8 | (uint32_t)(b * 17);
    }
    if (w->flip) {
        for (int i = 0; i < WF_W * WF_H; i++) pixels[i] = pal[w->pens[WF_W * WF_H - 1 - i] & 8191];
    } else {
        for (int i = 0; i < WF_W * WF_H; i++) pixels[i] = pal[w->pens[i] & 8191];
    }
}

// ---------------------------------------------------------------------------
// Sound: runs in step with the Z80's clock

static void sound_catch_up(wwfwfest *w) {
    unsigned long now = w->snd.cyc;
    if (now > w->ym_last_clock) {
        pg_ym2151_clock(w->ym, (uint32_t)(now - w->ym_last_clock));
        w->ym_last_clock = now;
        w->snd.int_pending = (uint8_t)pg_ym2151_irq(w->ym);
    }
    double t = (double)now;
    for (;;) {
        // next event among YM sample, OKI sample and output sample
        if (w->ym_next <= t && w->ym_next <= w->oki_next && w->ym_next <= w->out_next) {
            int32_t l, r;
            pg_ym2151_generate(w->ym, &l, &r);
            w->ym_prev = w->ym_cur;
            w->ym_cur = (l + r) / 2;
            w->ym_next += YM_CLOCKS_PER_SAMPLE;
        } else if (w->oki_next <= t && w->oki_next <= w->out_next) {
            w->oki_cur = pg_oki_sample(&w->oki);
            w->oki_next += OKI_PERIOD;
        } else if (w->out_next <= t) {
            // position between the last two YM samples
            double f = 1.0 - (w->ym_next - w->out_next) / YM_CLOCKS_PER_SAMPLE;
            if (f < 0) f = 0;
            if (f > 1) f = 1;
            float ym = (float)(w->ym_prev + (w->ym_cur - w->ym_prev) * f) / 32768.0f;
            float mix = ym * 0.45f + (float)w->oki_cur / 2048.0f * 0.47f;
            float out = mix - w->dc_in + 0.995f * w->dc_out;
            w->dc_in = mix;
            w->dc_out = out;
            int v = (int)(out * 0.9f * 32767.0f);
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            if (w->sample_count < WF_MAX_SAMPLES) w->samples[w->sample_count++] = (int16_t)v;
            w->out_next += OUT_PERIOD;
        } else {
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// Hooks for recompiled code

static void hook_fallback(m68k *z) {
    wwfwfest *w = (wwfwfest *)z->userdata;
    if (!z->stopped) {
        w->interp_steps++;
        uint32_t pc = z->pc;
        if (pc < 0x80000 && !(pc & 1)) w->missed[pc >> 4] |= (uint8_t)(1 << ((pc >> 1) & 7));
    }
    m68k_step(z);
}
static int hook_bank(m68k *z) { (void)z; return 0; }
static void hook_irq(m68k *z) { m68k_take_interrupts(z); }

static void snd_fallback(z80 *z) {
    wwfwfest *w = (wwfwfest *)z->userdata;
    if (!z->halted) {
        w->snd_interp_steps++;
        if (z->pc < 0xC000) w->snd_missed[z->pc >> 3] |= (uint8_t)(1 << (z->pc & 7));
    }
    z80_step(z);
}
static int snd_bank(z80 *z) { (void)z; return 0; }
static void snd_irq(z80 *z) { z80_take_interrupts(z); }

static int fetch16(void *user, uint32_t a) {
    wwfwfest *w = (wwfwfest *)user;
    if (a >= 0x80000 || (a & 1)) return -1;
    return w->maincpu[a] << 8 | w->maincpu[a + 1];
}

static int snd_fetch(void *user, int bank, uint16_t a) {
    (void)bank;
    wwfwfest *w = (wwfwfest *)user;
    return a < 0xC000 ? w->audiocpu[a] : -1;
}

// ---------------------------------------------------------------------------

wwfwfest *wwfwfest_create(void) {
    wwfwfest *w = (wwfwfest *)calloc(1, sizeof *w);
    if (!w) return NULL;
    w->maincpu = (uint8_t *)calloc(0x80000, 1);
    w->audiocpu = (uint8_t *)calloc(0x10000, 1);
    w->oki_rom = (uint8_t *)calloc(0x80000, 1);
    w->gfx1 = (uint8_t *)calloc(0x20000, 1);
    w->gfx2 = (uint8_t *)calloc(0x800000, 1);
    w->gfx3 = (uint8_t *)calloc(0x80000, 1);
    w->txt_gfx = (uint8_t *)malloc(4096 * 64);
    w->spr_gfx = (uint8_t *)malloc(32768 * 256);
    w->bg_gfx = (uint8_t *)malloc(4096 * 256);
    w->ym = pg_ym2151_create();
    if (!w->maincpu || !w->audiocpu || !w->oki_rom || !w->gfx1 || !w->gfx2 || !w->gfx3 || !w->txt_gfx ||
        !w->spr_gfx || !w->bg_gfx || !w->ym) {
        wwfwfest_destroy(w);
        return NULL;
    }
    // DIP switches as MAME's defaults (continue price as start, FBI logo on, 4 players)
    w->dsw1 = 0xEF;
    w->dsw2 = 0xFF;
    return w;
}

void wwfwfest_destroy(wwfwfest *w) {
    if (!w) return;
    pg_native_free(&w->native);
    pg_native_free(&w->snd_native);
    if (w->ym) pg_ym2151_destroy(w->ym);
    free(w->maincpu); free(w->audiocpu); free(w->oki_rom); free(w->gfx1); free(w->gfx2); free(w->gfx3);
    free(w->txt_gfx); free(w->spr_gfx); free(w->bg_gfx);
    free(w);
}

void wwfwfest_reset(wwfwfest *w) {
    decode_8x8(w->gfx1, w->txt_gfx, 4096);
    decode_sprites(w->gfx2, 0x800000, w->spr_gfx, 32768);
    decode_tiles(w->gfx3, 0x80000, w->bg_gfx, 4096);
    memset(w->fg0_ram, 0, sizeof w->fg0_ram);
    memset(w->fg_ram, 0, sizeof w->fg_ram);
    memset(w->bg_ram, 0, sizeof w->bg_ram);
    memset(w->spr_ram, 0, sizeof w->spr_ram);
    memset(w->spr_buf, 0, sizeof w->spr_buf);
    memset(w->pal_ram, 0, sizeof w->pal_ram);
    memset(w->work_ram, 0, sizeof w->work_ram);
    memset(w->z80_ram, 0, sizeof w->z80_ram);
    memset(w->pens, 0, sizeof w->pens);
    w->fg_scrollx = w->fg_scrolly = w->bg_scrollx = w->bg_scrolly = w->bg_tilebase = 0;
    w->pri = 0;
    w->flip = w->vblank = w->irq2 = w->irq3 = 0;
    w->soundlatch = 0;
    w->frames = 0;

    m68k *c = &w->cpu;
    memset(c, 0, sizeof *c);
    c->userdata = w;
    c->read8 = main_read8;
    c->read16 = main_read16;
    c->write8 = main_write8;
    c->write16 = main_write16;
    m68k_reset(c);

    z80 *s = &w->snd;
    memset(s, 0, sizeof *s);
    z80_init(s);  // clears the callbacks, so set them after
    s->read_byte = snd_read;
    s->write_byte = snd_write;
    s->port_in = snd_port_in;
    s->port_out = snd_port_out;
    s->userdata = w;
    s->int_data = 0xFF;

    pg_ym2151_reset(w->ym);
    pg_oki_init(&w->oki, w->oki_rom, 0x40000);
    w->ym_next = 0;
    w->oki_next = 0;
    w->out_next = 0;
    w->ym_last_clock = 0;
    w->ym_prev = w->ym_cur = 0;
    w->oki_cur = 0;
    w->dc_in = w->dc_out = 0;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int wwfwfest_recompile(wwfwfest *w, const uint32_t *extra, int extra_count, int check_each_insn) {
    pg_native_free(&w->native);
    pg_native_free(&w->snd_native);
    w->native_ok = w->snd_native_ok = 0;
    int n = extra_count > 0 ? extra_count : 0;
    uint32_t *main_entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(256 + n));
    uint32_t *snd_entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(3 + n));
    if (!main_entries || !snd_entries) {
        free(main_entries); free(snd_entries);
        snprintf(w->status, sizeof w->status, "Out of memory");
        return 0;
    }
    int mn = 0, sn = 0;
    // every exception vector that points into the program ROM
    for (int v = 1; v < 256; v++) {
        uint32_t a = (uint32_t)w->maincpu[v * 4] << 24 | (uint32_t)w->maincpu[v * 4 + 1] << 16 |
                     (uint32_t)w->maincpu[v * 4 + 2] << 8 | w->maincpu[v * 4 + 3];
        a &= 0xFFFFFF;
        if (a < 0x80000 && !(a & 1) && a >= 0x400) main_entries[mn++] = a;
    }
    snd_entries[sn++] = 0x0000;
    snd_entries[sn++] = 0x0038;
    snd_entries[sn++] = 0x0066;
    for (int i = 0; i < n; i++) {
        if (extra[i] & 0x1000000u) snd_entries[sn++] = extra[i] & 0xFFFF;
        else main_entries[mn++] = extra[i];
    }

    double t0 = now_ms();
    pg_m68k_config mc;
    memset(&mc, 0, sizeof mc);
    mc.fetch16 = fetch16;
    mc.user = w;
    mc.entries = main_entries;
    mc.entry_count = mn;
    mc.check_every_instruction = check_each_insn;
    pg_recomp_result mres, sres;
    int rc = pg_m68k_recompile(&mc, &mres);

    pg_recomp_config sc;
    memset(&sc, 0, sizeof sc);
    sc.fetch = snd_fetch;
    sc.user = w;
    sc.entries = snd_entries;
    sc.entry_count = sn;
    sc.check_every_instruction = check_each_insn;
    sc.irq_every_instruction = 1;
    int src = pg_z80_recompile(&sc, &sres);
    free(main_entries);
    free(snd_entries);
    double t1 = now_ms();

    if (rc || src) {
        if (!rc) free(mres.source);
        if (!src) free(sres.source);
        snprintf(w->status, sizeof w->status, "Recompiler failed; using the interpreter");
        return 0;
    }
    pg_native_hooks hooks = {(void *)hook_fallback, (void *)hook_bank, (void *)hook_irq};
    rc = pg_native_build(&w->native, pg_m68krt_text, pg_m68k_prelude, mres.source, &hooks);
    w->translated = mres.instructions;
    free(mres.source);
    pg_z80_hooks shooks = {snd_fallback, snd_bank, snd_irq};
    src = pg_z80_native_build(&w->snd_native, sres.source, &shooks);
    w->snd_translated = sres.instructions;
    free(sres.source);
    double t2 = now_ms();
    if (rc) {
        snprintf(w->status, sizeof w->status, "Native build failed, using the interpreter: %s", w->native.error);
        pg_native_free(&w->snd_native);
        return 0;
    }
    w->native_ok = 1;
    w->snd_native_ok = src == 0;
    snprintf(w->status, sizeof w->status,
             "Recompiled %d 68000 and %d Z80 instructions (%.0f ms) and compiled them (%.0f ms)",
             w->translated, w->snd_translated, t1 - t0, t2 - t1);
    return 1;
}

void wwfwfest_set_inputs(wwfwfest *w, uint32_t bits) {
    if ((bits & (WF_LEFT | WF_RIGHT)) == (WF_LEFT | WF_RIGHT)) bits &= ~(uint32_t)(WF_LEFT | WF_RIGHT);
    if ((bits & (WF_UP | WF_DOWN)) == (WF_UP | WF_DOWN)) bits &= ~(uint32_t)(WF_UP | WF_DOWN);
    w->inputs = bits;
}

static void run_main(wwfwfest *w, unsigned long until) {
    m68k *z = &w->cpu;
    if (w->native_ok) {
        ((m68k_run_fn)w->native.run)(z, until);
    } else {
        while (z->cyc < until) m68k_step(z);
    }
}

static void run_sound(wwfwfest *w, unsigned long until) {
    z80 *z = &w->snd;
    if (w->snd_native_ok) {
        ((pg_run_fn)w->snd_native.run)(z, until);
    } else {
        // as the native dispatcher: a new interrupt is taken before the slice's first instruction
        if (z->cyc < until && (z->nmi_pending || (z->int_pending && z->iff1))) z80_take_interrupts(z);
        while (z->cyc < until) z80_step(z);
    }
    sound_catch_up(w);
}

int wwfwfest_run_frame(wwfwfest *w, uint32_t *pixels, int16_t *audio) {
    w->sample_count = 0;
    w->rendered_to = 0;
    unsigned long base = w->frames * (unsigned long)CYCLES_PER_FRAME;
    for (int line = 0; line < LINES; line++) {
        if (line == 0) w->vblank = 0;
        if (line % 16 == 0) {
            if (line > 0) render_to(w, line);
            w->irq2 = 1;
        }
        if (line == 248) {
            w->vblank = 1;
            render_to(w, line);
            w->irq3 = 1;
        }
        update_irq(w);
        unsigned long end = base + (unsigned long)(line + 1) * CYCLES_PER_LINE;
        run_main(w, end);
        // the Z80 follows on its own clock
        unsigned long zend = (unsigned long)((double)end * (Z80_HZ / MAIN_HZ));
        run_sound(w, zend);
    }
    w->frames++;
    finish_picture(w, pixels);
    memcpy(audio, w->samples, sizeof(int16_t) * (size_t)w->sample_count);
    return w->sample_count;
}

int wwfwfest_take_missed(wwfwfest *w, uint32_t *out, int max) {
    int c = 0;
    for (uint32_t a = 0; a < 0x80000 && c < max; a += 2)
        if (w->missed[a >> 4] & (1 << ((a >> 1) & 7))) out[c++] = a;
    for (uint32_t a = 0; a < 0xC000 && c < max; a++)
        if (w->snd_missed[a >> 3] & (1 << (a & 7))) out[c++] = a | 0x1000000u;
    return c;
}

uint8_t wwfwfest_peek(wwfwfest *w, uint32_t a) { return a >= 0x1C0000 && a < 0x1C4000 ? w->work_ram[a & 0x3FFF] : 0; }
