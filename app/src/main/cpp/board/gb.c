// Game Boy board. See gb.h.
#define _POSIX_C_SOURCE 200809L
#include "gb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/sm83recomp.h"

#define CLOCK 4194304.0
#define FRAME_CYCLES 70224
#define LINE_CYCLES 456

typedef void (*sm83_run_fn)(sm83 *z, unsigned long until);
extern const char pg_sm83rt_text[];

enum { IF_VBLANK = 1, IF_STAT = 2, IF_TIMER = 4, IF_SERIAL = 8, IF_JOYPAD = 16 };
#define REG(a) (g->io[(a) & 0x7F])

// ---------------------------------------------------------------------------
// Cartridge

static void update_banks(gb *g) {
    uint32_t b;
    switch (g->mbc) {
    case 1: b = (g->bank_hi << 5 | (g->bank_lo ? g->bank_lo : 1)); break;
    case 3: b = g->bank_lo ? g->bank_lo : 1; break;
    case 5: b = g->bank_lo; break;
    default: b = 1; break;
    }
    g->cpu.rombank = (uint16_t)(b % g->rom_banks);
}

static uint8_t *eram_ptr(gb *g, uint16_t a) {
    if (!g->eram_size || !g->ram_on) return NULL;
    uint32_t bank = g->mbc == 1 ? (g->mbc1_mode ? g->bank_hi : 0) : g->ram_bank;
    uint32_t off = (bank * 0x2000 + (a & 0x1FFF)) % g->eram_size;
    return g->eram + off;
}

static void mbc_write(gb *g, uint16_t a, uint8_t v) {
    switch (g->mbc) {
    case 1:
        if (a < 0x2000) g->ram_on = (v & 0x0F) == 0x0A;
        else if (a < 0x4000) g->bank_lo = v & 0x1F;
        else if (a < 0x6000) g->bank_hi = v & 3;
        else g->mbc1_mode = v & 1;
        break;
    case 3:
        if (a < 0x2000) g->ram_on = (v & 0x0F) == 0x0A;
        else if (a < 0x4000) g->bank_lo = v & 0x7F;
        else if (a < 0x6000) g->ram_bank = v & 3;
        break;
    case 5:
        if (a < 0x2000) g->ram_on = (v & 0x0F) == 0x0A;
        else if (a < 0x3000) g->bank_lo = (g->bank_lo & 0x100) | v;
        else if (a < 0x4000) g->bank_lo = (g->bank_lo & 0xFF) | (uint32_t)(v & 1) << 8;
        else if (a < 0x6000) g->ram_bank = v & 0x0F;
        break;
    }
    update_banks(g);
}

// ---------------------------------------------------------------------------
// Timer and serial (caught up on demand)

static void timer_catch_up(gb *g) {
    unsigned long now = g->cpu.cyc;
    if (now <= g->timer_at) return;
    unsigned long n = now - g->timer_at;
    g->timer_at = now;
    uint8_t tac = REG(0xFF07);
    if (tac & 4) {
        static const int bit[4] = {9, 3, 5, 7};
        int b = bit[tac & 3] + 1;
        unsigned long ticks = (((unsigned long)g->div + n) >> b) - ((unsigned long)g->div >> b);
        while (ticks--) {
            if (++REG(0xFF05) == 0) {
                REG(0xFF05) = REG(0xFF06);
                g->cpu.iflag |= IF_TIMER;
            }
        }
    }
    g->div = (uint16_t)(g->div + n);
    if (g->serial_done && now >= g->serial_done) {
        g->serial_done = 0;
        REG(0xFF01) = 0xFF;
        REG(0xFF02) &= 0x7F;
        g->cpu.iflag |= IF_SERIAL;
    }
}

// ---------------------------------------------------------------------------
// Sound

static const uint8_t duty_wave[4] = {0x01, 0x81, 0x87, 0x7E};

static int sweep_calc(gb_chan *c) {
    int d = c->shadow >> c->sweep_shift;
    int f = c->sweep_dir ? c->shadow - d : c->shadow + d;
    if (f > 2047) c->on = 0;
    return f;
}

static void apu_frame_step(gb *g) {
    int s = g->seq_step;
    if (!(s & 1)) {
        for (int i = 0; i < 4; i++) {
            gb_chan *c = &g->ch[i];
            if (c->length_on && c->length > 0 && --c->length == 0) c->on = 0;
        }
    }
    if (s == 2 || s == 6) {
        gb_chan *c = &g->ch[0];
        if (--c->sweep_timer <= 0) {
            c->sweep_timer = c->sweep_period ? c->sweep_period : 8;
            if (c->sweep_on && c->sweep_period) {
                int f = sweep_calc(c);
                if (f <= 2047 && c->sweep_shift) {
                    c->shadow = f;
                    c->freq = f;
                    sweep_calc(c);
                }
            }
        }
    }
    if (s == 7) {
        for (int i = 0; i < 4; i++) {
            if (i == 2) continue;
            gb_chan *c = &g->ch[i];
            if (c->env_period && --c->env_timer <= 0) {
                c->env_timer = c->env_period;
                if (c->env_dir && c->vol < 15) c->vol++;
                else if (!c->env_dir && c->vol > 0) c->vol--;
            }
        }
    }
    g->seq_step = (s + 1) & 7;
}

static float mix_now(gb *g) {
    if (!g->apu_on) return 0;
    float l = 0, r = 0;
    uint8_t pan = REG(0xFF25);
    for (int i = 0; i < 4; i++) {
        gb_chan *c = &g->ch[i];
        if (!c->dac) continue;
        int d = 0;
        if (c->on) {
            switch (i) {
            case 0: case 1: d = (duty_wave[c->duty] >> (7 - c->pos)) & 1 ? c->vol : 0; break;
            case 2: {
                static const int shift[4] = {4, 0, 1, 2};
                uint8_t b = g->wave[c->pos >> 1];
                int s = (c->pos & 1) ? b & 15 : b >> 4;
                d = s >> shift[(REG(0xFF1C) >> 5) & 3];
                break;
            }
            default: d = (c->lfsr & 1) ? 0 : c->vol; break;
            }
        }
        float a = (float)d / 7.5f - 1.0f;
        if (pan & (0x10 << i)) l += a;
        if (pan & (0x01 << i)) r += a;
    }
    uint8_t vol = REG(0xFF24);
    l *= (float)(((vol >> 4) & 7) + 1) / 8.0f;
    r *= (float)((vol & 7) + 1) / 8.0f;
    return (l + r) / 8.0f;
}

static void apu_catch_up(gb *g) {
    unsigned long now = g->cpu.cyc;
    static const int noise_div[8] = {8, 16, 32, 48, 64, 80, 96, 112};
    const double out_period = CLOCK / GB_AUDIO_RATE;
    while (g->apu_at + 4 <= now) {
        g->apu_at += 4;
        if (g->apu_at >= g->seq_next) { g->seq_next += 8192; if (g->apu_on) apu_frame_step(g); }
        for (int i = 0; i < 4; i++) {
            gb_chan *c = &g->ch[i];
            if (!c->on) continue;
            c->timer -= 4;
            while (c->timer <= 0) {
                if (i < 2) { c->timer += (2048 - c->freq) * 4; c->pos = (c->pos + 1) & 7; }
                else if (i == 2) { c->timer += (2048 - c->freq) * 2; c->pos = (c->pos + 1) & 31; }
                else {
                    uint8_t nr43 = REG(0xFF22);
                    c->timer += noise_div[nr43 & 7] << (nr43 >> 4);
                    int x = (c->lfsr ^ (c->lfsr >> 1)) & 1;
                    c->lfsr = (uint16_t)((c->lfsr >> 1) | x << 14);
                    if (nr43 & 8) c->lfsr = (uint16_t)((c->lfsr & ~0x40) | x << 6);
                }
            }
        }
        g->acc += mix_now(g);
        g->acc_n++;
        if ((double)g->apu_at >= g->out_next) {
            g->out_next += out_period;
            float v = g->acc_n ? g->acc / (float)g->acc_n : 0;
            g->acc = 0;
            g->acc_n = 0;
            float out = v - g->dc_in + 0.995f * g->dc_out;
            g->dc_in = v;
            g->dc_out = out;
            int s = (int)(out * 0.8f * 32767.0f);
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            if (g->sample_count < GB_MAX_SAMPLES) g->samples[g->sample_count++] = (int16_t)s;
        }
    }
}

static void trigger(gb *g, int i) {
    gb_chan *c = &g->ch[i];
    c->on = c->dac;
    if (!c->length) c->length = i == 2 ? 256 : 64;
    if (i < 2) c->timer = (2048 - c->freq) * 4;
    else if (i == 2) { c->timer = (2048 - c->freq) * 2; c->pos = 0; }
    else { c->timer = 8; c->lfsr = 0x7FFF; }
    if (i != 2) {
        uint8_t env = REG(0xFF12 + i * 5);
        c->vol = env >> 4;
        c->env_dir = (env >> 3) & 1;
        c->env_period = env & 7;
        c->env_timer = c->env_period;
    }
    if (i == 0) {
        c->shadow = c->freq;
        c->sweep_timer = c->sweep_period ? c->sweep_period : 8;
        c->sweep_on = c->sweep_period || c->sweep_shift;
        if (c->sweep_shift) sweep_calc(c);
    }
}

static void apu_write(gb *g, uint16_t a, uint8_t v) {
    apu_catch_up(g);
    if (a >= 0xFF30) { g->wave[a - 0xFF30] = v; return; }
    if (!g->apu_on && a != 0xFF26) return;
    REG(a) = v;
    int i = a < 0xFF15 ? 0 : a < 0xFF1A ? 1 : a < 0xFF1F ? 2 : 3;
    gb_chan *c = &g->ch[i];
    switch (a) {
    case 0xFF10: c->sweep_period = (v >> 4) & 7; c->sweep_dir = (v >> 3) & 1; c->sweep_shift = v & 7; break;
    case 0xFF11: case 0xFF16: c->duty = v >> 6; c->length = 64 - (v & 63); break;
    case 0xFF12: case 0xFF17: case 0xFF21:
        c->dac = (v & 0xF8) != 0;
        if (!c->dac) c->on = 0;
        break;
    case 0xFF13: case 0xFF18: case 0xFF1D: c->freq = (c->freq & 0x700) | v; break;
    case 0xFF14: case 0xFF19: case 0xFF1E: case 0xFF23:
        if (i != 3) c->freq = (c->freq & 0xFF) | (v & 7) << 8;
        c->length_on = (v >> 6) & 1;
        if (v & 0x80) trigger(g, i);
        break;
    case 0xFF1A: c->dac = v >> 7; if (!c->dac) c->on = 0; break;
    case 0xFF1B: c->length = 256 - v; break;
    case 0xFF20: c->length = 64 - (v & 63); break;
    case 0xFF26:
        if (!(v & 0x80) && g->apu_on) {
            for (uint16_t r = 0xFF10; r < 0xFF26; r++) REG(r) = 0;
            memset(g->ch, 0, sizeof g->ch);
        }
        if ((v & 0x80) && !g->apu_on) g->seq_step = 0;
        g->apu_on = v >> 7;
        break;
    }
}

static uint8_t apu_read(gb *g, uint16_t a) {
    static const uint8_t mask[0x17] = {0x80, 0x3F, 0x00, 0xFF, 0xBF, 0xFF, 0x3F, 0x00, 0xFF, 0xBF, 0x7F, 0xFF,
                                       0x9F, 0xFF, 0xBF, 0xFF, 0xFF, 0x00, 0x00, 0xBF, 0x00, 0x00, 0x70};
    apu_catch_up(g);
    if (a >= 0xFF30) return g->wave[a - 0xFF30];
    if (a == 0xFF26) {
        uint8_t v = (uint8_t)(0x70 | (g->apu_on ? 0x80 : 0));
        for (int i = 0; i < 4; i++) if (g->ch[i].on) v |= (uint8_t)(1 << i);
        return v;
    }
    if (a > 0xFF26) return 0xFF;
    return REG(a) | mask[a - 0xFF10];
}

// ---------------------------------------------------------------------------
// LCD

static int lcd_on(gb *g) { return REG(0xFF40) & 0x80; }

static void stat_check(gb *g) {
    uint8_t stat = REG(0xFF41);
    int line = 0;
    if (lcd_on(g)) {
        if ((stat & 0x40) && g->ly == REG(0xFF45)) line = 1;
        if ((stat & 0x08) && g->mode == 0) line = 1;
        if ((stat & 0x10) && g->mode == 1) line = 1;
        if ((stat & 0x20) && g->mode == 2) line = 1;
    }
    if (line && !g->stat_line) g->cpu.iflag |= IF_STAT;
    g->stat_line = line;
}

static void render_line(gb *g) {
    int ly = g->ly;
    uint8_t lcdc = REG(0xFF40), bgp = REG(0xFF47);
    uint8_t *out = g->shade + ly * GB_W;
    uint8_t *bgc = g->line_bg;
    int scx = REG(0xFF43), scy = REG(0xFF42), wx = REG(0xFF4B) - 7, wy = REG(0xFF4A);
    int win = (lcdc & 0x20) && ly >= wy && wx < GB_W;
    for (int x = 0; x < GB_W; x++) {
        int ci = 0;
        if (lcdc & 0x01) {
            int px, py;
            uint16_t map;
            if (win && x >= wx) { px = x - wx; py = g->window_line; map = (lcdc & 0x40) ? 0x1C00 : 0x1800; }
            else { px = (x + scx) & 255; py = (ly + scy) & 255; map = (lcdc & 0x08) ? 0x1C00 : 0x1800; }
            uint8_t t = g->vram[map + (py >> 3) * 32 + (px >> 3)];
            uint16_t ta = (lcdc & 0x10) ? (uint16_t)(t * 16) : (uint16_t)(0x1000 + (int8_t)t * 16);
            ta = (uint16_t)(ta + (py & 7) * 2);
            int bit = 7 - (px & 7);
            ci = ((g->vram[ta] >> bit) & 1) | ((g->vram[ta + 1] >> bit) & 1) << 1;
        }
        bgc[x] = (uint8_t)ci;
        out[x] = (bgp >> (ci * 2)) & 3;
    }
    if (win && (lcdc & 0x01)) g->window_line++;
    if (lcdc & 0x02) {
        int h = (lcdc & 0x04) ? 16 : 8;
        int idx[10], n = 0;
        for (int i = 0; i < 40 && n < 10; i++) {
            int y = g->oam[i * 4] - 16;
            if (ly >= y && ly < y + h) idx[n++] = i;
        }
        // lower X first (then lower index) wins: draw the others first
        for (int a = 0; a < n; a++)
            for (int b = a + 1; b < n; b++) {
                int xa = g->oam[idx[a] * 4 + 1], xb = g->oam[idx[b] * 4 + 1];
                if (xb > xa || (xb == xa && idx[b] > idx[a])) { int t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
            }
        for (int k = 0; k < n; k++) {
            const uint8_t *s = g->oam + idx[k] * 4;
            int y = s[0] - 16, x0 = s[1] - 8, tile = s[2], attr = s[3];
            int row = ly - y;
            if (attr & 0x40) row = h - 1 - row;
            if (h == 16) tile &= 0xFE;
            uint16_t ta = (uint16_t)(tile * 16 + row * 2);
            uint8_t pal = (attr & 0x10) ? REG(0xFF49) : REG(0xFF48);
            for (int px = 0; px < 8; px++) {
                int x = x0 + px;
                if (x < 0 || x >= GB_W) continue;
                int bit = (attr & 0x20) ? px : 7 - px;
                int ci = ((g->vram[ta] >> bit) & 1) | ((g->vram[ta + 1] >> bit) & 1) << 1;
                if (!ci) continue;
                if ((attr & 0x80) && bgc[x]) continue;
                out[x] = (pal >> (ci * 2)) & 3;
            }
        }
    }
}

// Moves the LCD to its next mode; returns the cycle of the change after it.
static void ppu_advance(gb *g) {
    if (!lcd_on(g)) { g->ppu_next += LINE_CYCLES; return; }
    switch (g->mode) {
    case 2: g->mode = 3; g->ppu_next += 172; break;
    case 3: render_line(g); g->mode = 0; g->ppu_next += 204; break;
    case 0:
        g->ly++;
        if (g->ly == GB_H) { g->mode = 1; g->cpu.iflag |= IF_VBLANK; }
        else g->mode = 2;
        g->ppu_next += g->mode == 2 ? 80 : LINE_CYCLES;
        break;
    case 1:
        g->ly++;
        if (g->ly > 153) { g->ly = 0; g->window_line = 0; g->mode = 2; g->ppu_next += 80; }
        else g->ppu_next += LINE_CYCLES;
        break;
    }
    stat_check(g);
}

// ---------------------------------------------------------------------------
// Memory map

static uint8_t io_read(gb *g, uint16_t a) {
    if (a >= 0xFF10 && a < 0xFF40) return apu_read(g, a);
    switch (a) {
    case 0xFF00: {
        uint8_t sel = REG(0xFF00) & 0x30, v = 0x0F;
        if (!(sel & 0x10)) v &= (uint8_t)~(g->inputs & 0x0F);
        if (!(sel & 0x20)) v &= (uint8_t)~((g->inputs >> 4) & 0x0F);
        return (uint8_t)(0xC0 | sel | v);
    }
    case 0xFF04: timer_catch_up(g); return (uint8_t)(g->div >> 8);
    case 0xFF05: case 0xFF06: timer_catch_up(g); return REG(a);
    case 0xFF07: return REG(a) | 0xF8;
    case 0xFF0F: timer_catch_up(g); return g->cpu.iflag | 0xE0;
    case 0xFF41: return (uint8_t)(0x80 | (REG(a) & 0x78) | (lcd_on(g) && g->ly == REG(0xFF45) ? 4 : 0) | (lcd_on(g) ? g->mode : 0));
    case 0xFF44: return lcd_on(g) ? (uint8_t)g->ly : 0;
    case 0xFF02: timer_catch_up(g); return REG(a) | 0x7E;
    }
    return REG(a);
}

static void io_write(gb *g, uint16_t a, uint8_t v) {
    if (a >= 0xFF10 && a < 0xFF40) { apu_write(g, a, v); return; }
    switch (a) {
    case 0xFF00: REG(a) = v & 0x30; return;
    case 0xFF02:
        timer_catch_up(g);
        REG(a) = v;
        if ((v & 0x81) == 0x81) g->serial_done = g->cpu.cyc + 4096;
        return;
    case 0xFF04: timer_catch_up(g); g->div = 0; return;
    case 0xFF05: case 0xFF06: case 0xFF07: timer_catch_up(g); REG(a) = v; return;
    case 0xFF0F: timer_catch_up(g); g->cpu.iflag = v & 0x1F; return;
    case 0xFF40: {
        int was = lcd_on(g);
        REG(a) = v;
        if (was && !(v & 0x80)) { g->ly = 0; g->mode = 0; }
        if (!was && (v & 0x80)) { g->ly = 0; g->mode = 2; g->window_line = 0; g->ppu_next = g->cpu.cyc + 80; }
        stat_check(g);
        return;
    }
    case 0xFF41: REG(a) = v & 0x78; stat_check(g); return;
    case 0xFF44: return;
    case 0xFF45: REG(a) = v; stat_check(g); return;
    case 0xFF46: {
        uint16_t src = (uint16_t)(v << 8);
        for (int i = 0; i < 0xA0; i++) g->oam[i] = g->cpu.read(g, (uint16_t)(src + i));
        REG(a) = v;
        return;
    }
    }
    REG(a) = v;
}

static uint8_t bus_read(void *u, uint16_t a) {
    gb *g = (gb *)u;
    if (a < 0x4000) {
        if (g->mbc == 1 && g->mbc1_mode) return g->rom[((g->bank_hi << 5) % g->rom_banks) * 0x4000 + a];
        return g->rom[a];
    }
    if (a < 0x8000) return g->rom[(uint32_t)g->cpu.rombank * 0x4000 + (a & 0x3FFF)];
    if (a < 0xA000) return g->vram[a & 0x1FFF];
    if (a < 0xC000) { uint8_t *p = eram_ptr(g, a); return p ? *p : 0xFF; }
    if (a < 0xFE00) return g->wram[a & 0x1FFF];
    if (a < 0xFEA0) return g->oam[a - 0xFE00];
    if (a < 0xFF00) return 0xFF;
    if (a < 0xFF80) return io_read(g, a);
    if (a < 0xFFFF) return g->hram[a - 0xFF80];
    return g->cpu.ie;
}

static void bus_write(void *u, uint16_t a, uint8_t v) {
    gb *g = (gb *)u;
    if (a < 0x8000) { mbc_write(g, a, v); return; }
    if (a < 0xA000) { g->vram[a & 0x1FFF] = v; return; }
    if (a < 0xC000) { uint8_t *p = eram_ptr(g, a); if (p) *p = v; return; }
    if (a < 0xFE00) { g->wram[a & 0x1FFF] = v; return; }
    if (a < 0xFEA0) { g->oam[a - 0xFE00] = v; return; }
    if (a < 0xFF00) return;
    if (a < 0xFF80) { io_write(g, a, v); return; }
    if (a < 0xFFFF) { g->hram[a - 0xFF80] = v; return; }
    g->cpu.ie = v;
}

// ---------------------------------------------------------------------------
// Hooks for recompiled code

static void hook_fallback(sm83 *z) {
    gb *g = (gb *)z->userdata;
    if (!z->halted && !z->ei_delay) {
        g->interp_steps++;
        uint16_t pc = z->pc;
        if (pc < 0x8000) {
            uint32_t off = pc < 0x4000 ? pc : (uint32_t)z->rombank * 0x4000 + (pc & 0x3FFF);
            if (off < g->rom_size) g->missed[off >> 3] |= (uint8_t)(1 << (off & 7));
        }
    }
    sm83_step(z);
}
static int hook_bank(sm83 *z) { (void)z; return 0; }
static void hook_irq(sm83 *z) { sm83_take_irq(z); }

static int fetch(void *user, int bank, uint16_t a) {
    gb *g = (gb *)user;
    uint32_t off = a < 0x4000 ? a : (uint32_t)bank * 0x4000 + (a & 0x3FFF);
    if (a >= 0x8000 || off >= g->rom_size) return -1;
    return g->rom[off];
}

// ---------------------------------------------------------------------------

gb *gb_create(const uint8_t *image, int size, const char **error) {
    if (size < 0x8000 || size > 0x800000) { *error = "This doesn't look like a Game Boy cartridge (.gb)"; return NULL; }
    static const uint8_t logo[8] = {0xCE, 0xED, 0x66, 0x66, 0xCC, 0x0D, 0x00, 0x0B};
    if (memcmp(image + 0x104, logo, 8)) { *error = "No Nintendo logo in the header: not a Game Boy cartridge"; return NULL; }
    int type = image[0x147], mbc;
    switch (type) {
    case 0x00: case 0x08: case 0x09: mbc = 0; break;
    case 0x01: case 0x02: case 0x03: mbc = 1; break;
    case 0x0F: case 0x10: case 0x11: case 0x12: case 0x13: mbc = 3; break;
    case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: mbc = 5; break;
    default: *error = "This cartridge uses a memory controller PocketGen doesn't have yet"; return NULL;
    }
    gb *g = (gb *)calloc(1, sizeof *g);
    if (!g) { *error = "Out of memory"; return NULL; }
    uint32_t banks = 2;
    while (banks * 0x4000 < (uint32_t)size) banks <<= 1;
    g->rom_size = banks * 0x4000;
    g->rom_banks = banks;
    g->rom = (uint8_t *)calloc(g->rom_size, 1);
    g->missed = (uint8_t *)calloc(g->rom_size / 8, 1);
    static const uint32_t ram_sizes[6] = {0, 0x800, 0x2000, 0x8000, 0x20000, 0x10000};
    g->eram_size = image[0x149] < 6 ? ram_sizes[image[0x149]] : 0;
    if (g->eram_size) g->eram = (uint8_t *)calloc(g->eram_size, 1);
    if (!g->rom || !g->missed || (g->eram_size && !g->eram)) { gb_destroy(g); *error = "Out of memory"; return NULL; }
    memcpy(g->rom, image, (size_t)size);
    g->mbc = mbc;
    return g;
}

void gb_destroy(gb *g) {
    if (!g) return;
    pg_native_free(&g->native);
    free(g->rom);
    free(g->eram);
    free(g->missed);
    free(g);
}

void gb_reset(gb *g) {
    memset(g->vram, 0, sizeof g->vram);
    memset(g->wram, 0, sizeof g->wram);
    memset(g->oam, 0, sizeof g->oam);
    memset(g->hram, 0, sizeof g->hram);
    memset(g->io, 0, sizeof g->io);
    g->ram_on = g->mbc1_mode = 0;
    g->bank_lo = 1;
    g->bank_hi = g->ram_bank = 0;
    sm83 *c = &g->cpu;
    memset(c, 0, sizeof *c);
    c->userdata = g;
    c->read = bus_read;
    c->write = bus_write;
    sm83_reset(c);
    update_banks(g);
    // registers as the boot ROM leaves them
    REG(0xFF00) = 0x30;
    REG(0xFF40) = 0x91;
    REG(0xFF47) = 0xFC;
    REG(0xFF48) = REG(0xFF49) = 0xFF;
    REG(0xFF24) = 0x77;
    REG(0xFF25) = 0xF3;
    g->apu_on = 1;
    memset(g->ch, 0, sizeof g->ch);
    g->div = 0xABCC;
    g->timer_at = 0;
    g->ly = 0;
    g->mode = 2;
    g->window_line = 0;
    g->stat_line = 0;
    g->ppu_next = 80;
    g->serial_done = 0;
    g->frames = 0;
    g->apu_at = 0;
    g->seq_next = 8192;
    g->seq_step = 0;
    g->out_next = 0;
    g->dc_in = g->dc_out = 0;
    memset(g->shade, 0, sizeof g->shade);
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int gb_recompile(gb *g, const uint32_t *extra, int extra_count, int check_each_insn) {
    pg_native_free(&g->native);
    g->native_ok = 0;
    int n = extra_count > 0 ? extra_count : 0;
    uint32_t *entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(16 + n));
    if (!entries) { snprintf(g->status, sizeof g->status, "Out of memory"); return 0; }
    int en = 0;
    entries[en++] = 0x100;
    for (int v = 0; v < 8; v++) entries[en++] = (uint32_t)(v * 8);         // RST vectors
    for (int v = 0; v < 5; v++) entries[en++] = (uint32_t)(0x40 + v * 8);  // interrupts
    for (int i = 0; i < n; i++) entries[en++] = extra[i];
    double t0 = now_ms();
    pg_sm83_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.fetch = fetch;
    cfg.user = g;
    cfg.entries = entries;
    cfg.entry_count = en;
    cfg.check_every_instruction = check_each_insn;
    pg_recomp_result res;
    int rc = pg_sm83_recompile(&cfg, &res);
    free(entries);
    double t1 = now_ms();
    if (rc) { snprintf(g->status, sizeof g->status, "Recompiler failed; using the interpreter"); return 0; }
    pg_native_hooks hooks = {(void *)hook_fallback, (void *)hook_bank, (void *)hook_irq};
    rc = pg_native_build(&g->native, pg_sm83rt_text, pg_sm83_prelude, res.source, &hooks);
    g->translated = res.instructions;
    free(res.source);
    double t2 = now_ms();
    if (rc) { snprintf(g->status, sizeof g->status, "Native build failed, using the interpreter: %s", g->native.error); return 0; }
    g->native_ok = 1;
    snprintf(g->status, sizeof g->status, "Recompiled %d SM83 instructions (%.0f ms) and compiled them (%.0f ms)",
             g->translated, t1 - t0, t2 - t1);
    return 1;
}

void gb_set_inputs(gb *g, uint32_t bits) {
    if ((bits & (GB_LEFT | GB_RIGHT)) == (GB_LEFT | GB_RIGHT)) bits &= ~(uint32_t)(GB_LEFT | GB_RIGHT);
    if ((bits & (GB_UP | GB_DOWN)) == (GB_UP | GB_DOWN)) bits &= ~(uint32_t)(GB_UP | GB_DOWN);
    if (bits & ~g->inputs) g->cpu.iflag |= IF_JOYPAD;
    g->inputs = bits;
}

static void run_cpu(gb *g, unsigned long until) {
    sm83 *z = &g->cpu;
    if (g->native_ok) { ((sm83_run_fn)g->native.run)(z, until); return; }
    while (z->cyc < until) {
        if (z->halted && !(z->ie & z->iflag & 0x1F)) { z->cyc = until; break; }
        sm83_step(z);
    }
}

int gb_run_frame(gb *g, uint32_t *pixels, int16_t *audio) {
    g->sample_count = 0;
    unsigned long end = g->frames * (unsigned long)FRAME_CYCLES + FRAME_CYCLES;
    while (g->cpu.cyc < end) {
        unsigned long until = g->ppu_next < end ? g->ppu_next : end;
        if (g->serial_done && g->serial_done < until) until = g->serial_done;
        // the timer can fire inside a slice: keep slices short while it runs
        if ((REG(0xFF07) & 4) && until > g->cpu.cyc + 128) until = g->cpu.cyc + 128;
        if (until > g->cpu.cyc) run_cpu(g, until);
        timer_catch_up(g);
        while (g->cpu.cyc >= g->ppu_next) ppu_advance(g);
    }
    apu_catch_up(g);
    g->frames++;
    static const uint32_t pal[4] = {0xFFE0F8D0u, 0xFF88C070u, 0xFF346856u, 0xFF081820u};
    if (lcd_on(g)) for (int i = 0; i < GB_W * GB_H; i++) pixels[i] = pal[g->shade[i]];
    else for (int i = 0; i < GB_W * GB_H; i++) pixels[i] = pal[0];
    memcpy(audio, g->samples, sizeof(int16_t) * (size_t)g->sample_count);
    return g->sample_count;
}

int gb_take_missed(gb *g, uint32_t *out, int max) {
    int c = 0;
    for (uint32_t off = 0; off < g->rom_size && c < max; off++)
        if (g->missed[off >> 3] & (1 << (off & 7))) {
            uint32_t bank = off >> 14, a = off & 0x3FFF;
            out[c++] = bank == 0 ? a : (bank << 16 | (0x4000 + a));
        }
    return c;
}

uint8_t gb_peek(gb *g, uint32_t a) {
    if (a >= 0x8000 && a < 0xA000) return g->vram[a & 0x1FFF];  // tile maps: what is on screen
    if (a >= 0xC000 && a < 0xE000) return g->wram[a & 0x1FFF];
    if (a >= 0xFF80 && a < 0xFFFF) return g->hram[a - 0xFF80];
    if (a >= 0xFF00 && a < 0xFF80) return g->io[a & 0x7F];
    return 0;
}
