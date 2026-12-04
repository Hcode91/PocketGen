// WWF Superstars board. See wwfsstar.h.
#define _POSIX_C_SOURCE 200809L
#include "wwfsstar.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/m68krecomp.h"
#include "../recomp/z80native.h"
#include "../recomp/z80recomp.h"

#define LINES 272
#define CYCLES_PER_LINE 640                 // 10 MHz, 320 pixels at 5 MHz
#define CYCLES_PER_FRAME (LINES * CYCLES_PER_LINE)
#define Z80_HZ 3579545.0
#define MAIN_HZ 10000000.0
#define VIS_TOP 8                           // visible bitmap lines 8..247
#define YM_CLOCKS_PER_SAMPLE 64
#define OKI_PERIOD (Z80_HZ / 8000.0)        // 1.056 MHz / 132
#define OUT_PERIOD (Z80_HZ / WWF_AUDIO_RATE)

typedef void (*m68k_run_fn)(m68k *z, unsigned long until);

extern const char pg_m68krt_text[];

// ---------------------------------------------------------------------------
// 68000 memory map

static uint8_t io_read8(wwfsstar *w, uint32_t a) {
    uint32_t in = w->inputs;
    switch (a) {
    case 0x180001: return w->dsw1;
    case 0x180003: return w->dsw2;
    case 0x180005: {
        uint8_t v = 0;
        if (in & WWF_RIGHT) v |= 0x01;
        if (in & WWF_LEFT) v |= 0x02;
        if (in & WWF_UP) v |= 0x04;
        if (in & WWF_DOWN) v |= 0x08;
        if (in & WWF_B1) v |= 0x10;
        if (in & WWF_B2) v |= 0x20;
        if (in & WWF_START_A) v |= 0x80;
        return (uint8_t)~v;
    }
    case 0x180007: {
        uint8_t v = 0;
        if (in & WWF_START_C) v |= 0x40;
        if (in & WWF_START_B) v |= 0x80;
        return (uint8_t)~v;
    }
    case 0x180009: {
        uint8_t v = 0xFE;
        if (in & WWF_COIN) v &= (uint8_t)~0x02;
        if (in & WWF_SERVICE) v &= (uint8_t)~0x08;
        return (uint8_t)(v | (w->vblank ? 1 : 0));
    }
    }
    return 0;
}

static uint8_t main_read8(void *u, uint32_t a) {
    wwfsstar *w = (wwfsstar *)u;
    if (a < 0x40000) return w->maincpu[a];
    switch (a >> 16) {
    case 0x08: if (a < 0x081000) return w->fg_ram[a & 0xFFF]; break;
    case 0x0C: if (a < 0x0C1000) return w->bg_ram[a & 0xFFF]; break;
    case 0x10: if (a < 0x100400) return w->spr_ram[a & 0x3FF]; break;
    case 0x14: if (a < 0x140300) return w->pal_ram[a & 0x3FF]; break;
    case 0x18: return (a & 1) ? io_read8(w, a) : 0;
    case 0x1C: return w->work_ram[a & 0x3FFF];
    }
    return 0;
}

static uint16_t main_read16(void *u, uint32_t a) {
    wwfsstar *w = (wwfsstar *)u;
    if (a < 0x40000) return (uint16_t)(w->maincpu[a] << 8 | w->maincpu[a + 1]);
    if (a >= 0x1C0000) return (uint16_t)(w->work_ram[a & 0x3FFF] << 8 | w->work_ram[(a & 0x3FFF) + 1]);
    return (uint16_t)(main_read8(u, a) << 8 | main_read8(u, a + 1));
}

static void update_irq(wwfsstar *w) { w->cpu.irq_level = w->irq6 ? 6 : w->irq5 ? 5 : 0; }

static void io_write(wwfsstar *w, uint32_t a, uint8_t v, int is_word_low) {
    (void)is_word_low;
    switch (a & ~1u) {
    case 0x180000: w->irq6 = 0; update_irq(w); break;
    case 0x180002: w->irq5 = 0; update_irq(w); break;
    case 0x180004: case 0x180006: {
        uint16_t *s = &w->scroll[(a >> 1) & 1];
        *s = (a & 1) ? (uint16_t)((*s & 0xFF00) | v) : (uint16_t)((*s & 0x00FF) | v << 8);
        break;
    }
    case 0x180008:
        if (a & 1) { w->soundlatch = v; z80_gen_nmi(&w->snd); }
        break;
    case 0x18000A:
        if (a & 1) w->flip = v & 1;
        break;
    }
}

static void main_write8(void *u, uint32_t a, uint8_t v) {
    wwfsstar *w = (wwfsstar *)u;
    switch (a >> 16) {
    case 0x08: if (a < 0x081000) w->fg_ram[a & 0xFFF] = v; break;
    case 0x0C: if (a < 0x0C1000) w->bg_ram[a & 0xFFF] = v; break;
    case 0x10: if (a < 0x100400) w->spr_ram[a & 0x3FF] = v; break;
    case 0x14: if (a < 0x140300) w->pal_ram[a & 0x3FF] = v; break;
    case 0x18: io_write(w, a, v, 0); break;
    case 0x1C: w->work_ram[a & 0x3FFF] = v; break;
    }
}

static void main_write16(void *u, uint32_t a, uint16_t v) {
    wwfsstar *w = (wwfsstar *)u;
    if (a >= 0x1C0000) {
        w->work_ram[a & 0x3FFF] = (uint8_t)(v >> 8);
        w->work_ram[(a & 0x3FFF) + 1] = (uint8_t)v;
        return;
    }
    if ((a >> 16) == 0x18) {
        if (a <= 0x180002) { io_write(w, a, 0, 0); return; }
        if (a == 0x180004 || a == 0x180006) { w->scroll[(a >> 1) & 1] = v; return; }
        io_write(w, a + 1, (uint8_t)v, 1);
        return;
    }
    main_write8(u, a, (uint8_t)(v >> 8));
    main_write8(u, a + 1, (uint8_t)v);
}

// ---------------------------------------------------------------------------
// Z80 memory map

static uint8_t snd_read(void *u, uint16_t a) {
    wwfsstar *w = (wwfsstar *)u;
    if (a < 0x8000) return w->audiocpu[a];
    if (a < 0x8800) return w->z80_ram[a & 0x7FF];
    if (a == 0x8800 || a == 0x8801) return pg_ym2151_read(w->ym, a & 1);
    if (a == 0x9800) return pg_oki_read(&w->oki);
    if (a == 0xA000) return w->soundlatch;
    return 0xFF;
}

static void snd_write(void *u, uint16_t a, uint8_t v) {
    wwfsstar *w = (wwfsstar *)u;
    if (a >= 0x8000 && a < 0x8800) w->z80_ram[a & 0x7FF] = v;
    else if (a == 0x8800 || a == 0x8801) {
        pg_ym2151_write(w->ym, a & 1, v);
        w->snd.int_pending = (uint8_t)pg_ym2151_irq(w->ym);
    } else if (a == 0x9800) pg_oki_write(&w->oki, v);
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

static void decode_16x16(const uint8_t *src, uint32_t region_bytes, uint8_t *dst, int count) {
    uint32_t half = region_bytes / 2 * 8;
    const uint32_t planes[4] = {half, half + 4, 0, 4};
    static const int xo[16] = {3, 2, 1, 0, 131, 130, 129, 128, 259, 258, 257, 256, 387, 386, 385, 384};
    for (int t = 0; t < count; t++)
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                uint32_t off = (uint32_t)t * 512 + (uint32_t)y * 8 + (uint32_t)xo[x];
                int p = 0;
                for (int pl = 0; pl < 4; pl++) p = p << 1 | bit_at(src, planes[pl] + off);
                dst[t * 256 + y * 16 + x] = (uint8_t)p;
            }
}

// ---------------------------------------------------------------------------
// Video: BG0 at the back, sprites, FG0 in front

static void draw_band(wwfsstar *w, int y0, int y1) {  // bitmap lines y0..y1
    if (y0 < VIS_TOP) y0 = VIS_TOP;
    if (y1 > VIS_TOP + WWF_H - 1) y1 = VIS_TOP + WWF_H - 1;
    if (y0 > y1) return;
    int sx = w->scroll[0] & 511, sy = w->scroll[1] & 511;
    for (int y = y0; y <= y1; y++) {
        uint16_t *row = w->pens + (y - VIS_TOP) * WWF_W;
        int ty = (y + sy) & 511;
        for (int x = 0; x < WWF_W; x++) {
            int tx = (x + sx) & 511;
            int col = tx >> 4, r = ty >> 4;
            int idx = (col & 0x0F) + ((r & 0x0F) << 4) + ((col & 0x10) << 4) + ((r & 0x10) << 5);
            const uint8_t *t = w->bg_ram + idx * 4;
            int code = t[3] | (t[1] & 0x0F) << 8;
            int color = (t[1] >> 4) & 7;
            int px = tx & 15;
            if (t[1] & 0x80) px = 15 - px;
            row[x] = (uint16_t)(256 + color * 16 + w->bg_gfx[code * 256 + (ty & 15) * 16 + px]);
        }
    }
    // sprites, five words each, later ones on top
    for (int off = 0; off + 10 <= 0x400; off += 10) {
        const uint8_t *s = w->spr_ram + off;
        int w0 = s[1], w1 = s[3], w2 = s[5], w3 = s[7], w4 = s[9];
        if (!(w1 & 1)) continue;
        int ypos = w0 | (w1 & 4) << 6;
        ypos = ((256 - ypos) & 0x1FF) - 16;
        int xpos = w4 | (w1 & 8) << 5;
        xpos = ((256 - xpos) & 0x1FF) - 16;
        int flipx = (w2 >> 7) & 1, flipy = (w2 >> 6) & 1;
        int chain = ((w1 >> 1) & 1) + 1;
        int number = (w3 | (w2 & 0x3F) << 8) & ~(chain - 1);
        int color = (w1 >> 4) & 15;
        if (w->flip) { flipx = !flipx; flipy = !flipy; ypos = 240 - ypos; xpos = 240 - xpos; }
        for (int c = 0; c < chain; c++) {
            int dy;
            if (w->flip) dy = !flipy ? ypos + 16 * c : ypos + 16 * (chain - 1) - 16 * c;
            else dy = !flipy ? ypos - 16 * (chain - 1) + 16 * c : ypos - 16 * c;
            if (dy + 15 < y0 || dy > y1) continue;
            const uint8_t *g = w->spr_gfx + (size_t)((number + c) & 16383) * 256;
            for (int yy = 0; yy < 16; yy++) {
                int y = dy + yy;
                if (y < y0 || y > y1) continue;
                int gy = flipy ? 15 - yy : yy;
                uint16_t *row = w->pens + (y - VIS_TOP) * WWF_W;
                for (int xx = 0; xx < 16; xx++) {
                    int x = xpos + xx;
                    if (x < 0 || x >= WWF_W) continue;
                    uint8_t p = g[gy * 16 + (flipx ? 15 - xx : xx)];
                    if (p) row[x] = (uint16_t)(128 + color * 16 + p);
                }
            }
        }
    }
    for (int y = y0; y <= y1; y++) {
        uint16_t *row = w->pens + (y - VIS_TOP) * WWF_W;
        int ty = y & 255;
        for (int x = 0; x < WWF_W; x++) {
            const uint8_t *t = w->fg_ram + ((ty >> 3) * 32 + (x >> 3)) * 4;
            int code = t[3] | (t[1] & 0x0F) << 8;
            uint8_t p = w->fg_gfx[code * 64 + (ty & 7) * 8 + (x & 7)];
            if (p) row[x] = (uint16_t)(((t[1] >> 4) & 15) * 16 + p);
        }
    }
}

static void render_to(wwfsstar *w, int line) {  // draws bitmap lines up to line-1
    if (line > w->rendered_to) draw_band(w, w->rendered_to, line - 1);
    if (line > w->rendered_to) w->rendered_to = line;
}

static void finish_picture(wwfsstar *w, uint32_t *pixels) {
    uint32_t pal[384];
    for (int i = 0; i < 384; i++) {
        int v = w->pal_ram[i * 2] << 8 | w->pal_ram[i * 2 + 1];
        int r = v & 15, g = (v >> 4) & 15, b = (v >> 8) & 15;
        pal[i] = 0xFF000000u | (uint32_t)(r * 17) << 16 | (uint32_t)(g * 17) << 8 | (uint32_t)(b * 17);
    }
    if (w->flip) {
        for (int i = 0; i < WWF_W * WWF_H; i++) pixels[i] = pal[w->pens[WWF_W * WWF_H - 1 - i] % 384];
    } else {
        for (int i = 0; i < WWF_W * WWF_H; i++) pixels[i] = pal[w->pens[i] % 384];
    }
}

// ---------------------------------------------------------------------------
// Sound: runs in step with the Z80's clock

static void sound_catch_up(wwfsstar *w) {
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
            if (w->sample_count < WWF_MAX_SAMPLES) w->samples[w->sample_count++] = (int16_t)v;
            w->out_next += OUT_PERIOD;
        } else {
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// Hooks for recompiled code

static void hook_fallback(m68k *z) {
    wwfsstar *w = (wwfsstar *)z->userdata;
    if (!z->stopped) {
        w->interp_steps++;
        uint32_t pc = z->pc;
        if (pc < 0x40000 && !(pc & 1)) w->missed[pc >> 4] |= (uint8_t)(1 << ((pc >> 1) & 7));
    }
    m68k_step(z);
}
static int hook_bank(m68k *z) { (void)z; return 0; }
static void hook_irq(m68k *z) { m68k_take_interrupts(z); }

static void snd_fallback(z80 *z) {
    wwfsstar *w = (wwfsstar *)z->userdata;
    if (!z->halted) {
        w->snd_interp_steps++;
        if (z->pc < 0x8000) w->snd_missed[z->pc >> 3] |= (uint8_t)(1 << (z->pc & 7));
    }
    z80_step(z);
}
static int snd_bank(z80 *z) { (void)z; return 0; }
static void snd_irq(z80 *z) { z80_take_interrupts(z); }

static int fetch16(void *user, uint32_t a) {
    wwfsstar *w = (wwfsstar *)user;
    if (a >= 0x40000 || (a & 1)) return -1;
    return w->maincpu[a] << 8 | w->maincpu[a + 1];
}

static int snd_fetch(void *user, int bank, uint16_t a) {
    (void)bank;
    wwfsstar *w = (wwfsstar *)user;
    return a < 0x8000 ? w->audiocpu[a] : -1;
}

// ---------------------------------------------------------------------------

wwfsstar *wwfsstar_create(void) {
    wwfsstar *w = (wwfsstar *)calloc(1, sizeof *w);
    if (!w) return NULL;
    w->maincpu = (uint8_t *)calloc(0x40000, 1);
    w->audiocpu = (uint8_t *)calloc(0x8000, 1);
    w->oki_rom = (uint8_t *)calloc(0x40000, 1);
    w->fgtiles = (uint8_t *)calloc(0x20000, 1);
    w->sprites = (uint8_t *)calloc(0x200000, 1);
    w->bgtiles = (uint8_t *)calloc(0x80000, 1);
    w->fg_gfx = (uint8_t *)malloc(4096 * 64);
    w->spr_gfx = (uint8_t *)malloc(16384 * 256);
    w->bg_gfx = (uint8_t *)malloc(4096 * 256);
    w->ym = pg_ym2151_create();
    if (!w->maincpu || !w->audiocpu || !w->oki_rom || !w->fgtiles || !w->sprites || !w->bgtiles || !w->fg_gfx ||
        !w->spr_gfx || !w->bg_gfx || !w->ym) {
        wwfsstar_destroy(w);
        return NULL;
    }
    // DIP switches as MAME's defaults: 1 coin 1 credit, normal difficulty, demo sounds on
    w->dsw1 = 0xFF;
    w->dsw2 = 0xFF;
    return w;
}

void wwfsstar_destroy(wwfsstar *w) {
    if (!w) return;
    pg_native_free(&w->native);
    pg_native_free(&w->snd_native);
    if (w->ym) pg_ym2151_destroy(w->ym);
    free(w->maincpu); free(w->audiocpu); free(w->oki_rom); free(w->fgtiles); free(w->sprites); free(w->bgtiles);
    free(w->fg_gfx); free(w->spr_gfx); free(w->bg_gfx);
    free(w);
}

void wwfsstar_reset(wwfsstar *w) {
    decode_8x8(w->fgtiles, w->fg_gfx, 4096);
    decode_16x16(w->sprites, 0x200000, w->spr_gfx, 16384);
    decode_16x16(w->bgtiles, 0x80000, w->bg_gfx, 4096);
    memset(w->fg_ram, 0, sizeof w->fg_ram);
    memset(w->bg_ram, 0, sizeof w->bg_ram);
    memset(w->spr_ram, 0, sizeof w->spr_ram);
    memset(w->pal_ram, 0, sizeof w->pal_ram);
    memset(w->work_ram, 0, sizeof w->work_ram);
    memset(w->z80_ram, 0, sizeof w->z80_ram);
    memset(w->pens, 0, sizeof w->pens);
    w->scroll[0] = w->scroll[1] = 0;
    w->flip = w->vblank = w->irq5 = w->irq6 = 0;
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
    w->z80_base = 0;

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

int wwfsstar_recompile(wwfsstar *w, const uint32_t *extra, int extra_count, int check_each_insn) {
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
        if (a < 0x40000 && !(a & 1) && a >= 0x400) main_entries[mn++] = a;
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

void wwfsstar_set_inputs(wwfsstar *w, uint32_t bits) {
    if ((bits & (WWF_LEFT | WWF_RIGHT)) == (WWF_LEFT | WWF_RIGHT)) bits &= ~(uint32_t)(WWF_LEFT | WWF_RIGHT);
    if ((bits & (WWF_UP | WWF_DOWN)) == (WWF_UP | WWF_DOWN)) bits &= ~(uint32_t)(WWF_UP | WWF_DOWN);
    w->inputs = bits;
}

static void run_main(wwfsstar *w, unsigned long until) {
    m68k *z = &w->cpu;
    if (w->native_ok) {
        ((m68k_run_fn)w->native.run)(z, until);
    } else {
        while (z->cyc < until) m68k_step(z);
    }
}

static void run_sound(wwfsstar *w, unsigned long until) {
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

int wwfsstar_run_frame(wwfsstar *w, uint32_t *pixels, int16_t *audio) {
    w->sample_count = 0;
    w->rendered_to = 0;
    unsigned long base = w->frames * (unsigned long)CYCLES_PER_FRAME;
    for (int line = 0; line < LINES; line++) {
        if (line == 0) w->vblank = 0;
        if (line % 16 == 0) {
            if (line > 0) render_to(w, line);
            w->irq5 = 1;
        }
        if (line == 240) {
            w->vblank = 1;
            render_to(w, line);
            w->irq6 = 1;
        }
        if (line == 248) render_to(w, line);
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

int wwfsstar_take_missed(wwfsstar *w, uint32_t *out, int max) {
    int c = 0;
    for (uint32_t a = 0; a < 0x40000 && c < max; a += 2)
        if (w->missed[a >> 4] & (1 << ((a >> 1) & 7))) out[c++] = a;
    for (uint32_t a = 0; a < 0x8000 && c < max; a++)
        if (w->snd_missed[a >> 3] & (1 << (a & 7))) out[c++] = a | 0x1000000u;
    return c;
}

uint8_t wwfsstar_peek(wwfsstar *w, uint32_t a) { return a >= 0x1C0000 && a < 0x1C4000 ? w->work_ram[a & 0x3FFF] : 0; }
