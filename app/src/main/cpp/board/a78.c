// Atari 7800-compatible console. See a78.h.
#define _POSIX_C_SOURCE 200809L
#include "a78.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/m6502recomp.h"

#define CPU_HZ 1789772.5
#define LINES 263
#define DMA_TOP 16        // first line of MARIA DMA (fetches the display list list)
#define DMA_BOTTOM 258    // last DMA line
#define VIS_TOP 26        // first line written to the output picture
#define DMA_START 7       // CPU cycles of HBLANK before DMA takes the bus
#define SND_DIV 57        // CPU cycles per TIA audio clock (31.4 kHz)

typedef void (*m6502_run_fn)(m6502 *z, unsigned long until);

// MARIA register offsets ($20 + n)
enum { R_BACKGRND = 0x00, R_WSYNC = 0x04, R_MSTAT = 0x08, R_DPPH = 0x0C, R_DPPL = 0x10,
       R_CHARBASE = 0x14, R_CTRL = 0x1C };

static uint32_t palette[256];

static void build_palette(void) {
    // NTSC: hue in the high nibble (0 = grey, 1 = gold ... 15), luma in the low nibble.
    const double pi = 3.14159265358979;
    for (int c = 0; c < 256; c++) {
        int hue = c >> 4, lum = c & 15;
        double y = 0.06 + 0.88 * lum / 15.0, i = 0, q = 0;
        if (hue) {
            double ang = (-15.0 + (hue - 1) * 25.7) * pi / 180.0;
            i = 0.24 * cos(ang);
            q = 0.24 * sin(ang);
        }
        double r = y + 0.956 * i + 0.621 * q;
        double g = y - 0.272 * i - 0.647 * q;
        double b = y - 1.106 * i + 1.703 * q;
        int R = (int)(r * 255 + 0.5), G = (int)(g * 255 + 0.5), B = (int)(b * 255 + 0.5);
        R = R < 0 ? 0 : R > 255 ? 255 : R;
        G = G < 0 ? 0 : G > 255 ? 255 : G;
        B = B < 0 ? 0 : B > 255 ? 255 : B;
        palette[c] = 0xFF000000u | (uint32_t)R << 16 | (uint32_t)G << 8 | (uint32_t)B;
    }
}

// ---------------------------------------------------------------------------
// Sound: two TIA channels, clocked lazily at 31.4 kHz.

#define POLY4_SIZE 15
#define POLY5_SIZE 31
#define POLY9_SIZE 511
static uint8_t bit4[POLY4_SIZE], bit5[POLY5_SIZE], bit9[POLY9_SIZE], div31[POLY5_SIZE];

static void build_polys(void) {
    unsigned r = 0xF;
    for (int i = 0; i < POLY4_SIZE; i++) { bit4[i] = r & 1; r = (r >> 1) | ((((r) ^ (r >> 1)) & 1) << 3); }
    r = 0x1F;
    for (int i = 0; i < POLY5_SIZE; i++) { bit5[i] = r & 1; r = (r >> 1) | ((((r) ^ (r >> 2)) & 1) << 4); }
    r = 0x1FF;
    for (int i = 0; i < POLY9_SIZE; i++) { bit9[i] = r & 1; r = (r >> 1) | ((((r) ^ (r >> 4)) & 1) << 8); }
    memset(div31, 0, sizeof div31);
    div31[0] = div31[18] = 1;
}

static void snd_update_div(a78 *s, int ch) {
    int v = s->audf[ch] + 1;
    if ((s->audc[ch] & 0x0C) == 0x0C) v *= 3;
    if (s->audc[ch] == 0) {
        s->div_max[ch] = 0;
        s->div_cnt[ch] = 0;
        s->outvol[ch] = s->audv[ch];
    } else if (v != s->div_max[ch]) {
        s->div_max[ch] = v;
        if (s->div_cnt[ch] == 0 || v < s->div_cnt[ch]) s->div_cnt[ch] = v;
    }
}

static int snd_tick(a78 *s) {
    for (int ch = 0; ch < 2; ch++) {
        if (s->div_cnt[ch] > 1) { s->div_cnt[ch]--; continue; }
        if (s->div_cnt[ch] != 1) continue;
        s->div_cnt[ch] = s->div_max[ch];
        uint8_t c = s->audc[ch];
        if (++s->p5[ch] == POLY5_SIZE) s->p5[ch] = 0;
        if (!(c & 0x02) || (!(c & 0x01) && div31[s->p5[ch]]) || ((c & 0x01) && bit5[s->p5[ch]])) {
            if (c & 0x04) {
                s->outvol[ch] = s->outvol[ch] ? 0 : s->audv[ch];
            } else if (c & 0x08) {
                if (c == 0x08) {
                    if (++s->p9[ch] == POLY9_SIZE) s->p9[ch] = 0;
                    s->outvol[ch] = bit9[s->p9[ch]] ? s->audv[ch] : 0;
                } else {
                    s->outvol[ch] = bit5[s->p5[ch]] ? s->audv[ch] : 0;
                }
            } else {
                if (++s->p4[ch] == POLY4_SIZE) s->p4[ch] = 0;
                s->outvol[ch] = bit4[s->p4[ch]] ? s->audv[ch] : 0;
            }
        }
    }
    return s->outvol[0] + s->outvol[1];
}

static void snd_catch_up(a78 *s) {
    unsigned long now = s->cpu.cyc;
    const double step = CPU_HZ / A78_AUDIO_RATE;
    while (s->snd_next_tick <= now) {
        s->acc += snd_tick(s);
        s->acc_n++;
        s->snd_next_tick += SND_DIV;
        while ((double)s->snd_next_tick >= s->sample_clock) {
            s->sample_clock += step;
            float in = s->acc_n ? (float)s->acc * 700.0f / (float)s->acc_n : s->dc_prev_in;
            s->acc = 0;
            s->acc_n = 0;
            float out = in - s->dc_prev_in + 0.995f * s->dc_prev_out;
            s->dc_prev_in = in;
            s->dc_prev_out = out;
            if (out > 32767.0f) out = 32767.0f;
            if (out < -32768.0f) out = -32768.0f;
            if (s->sample_count < A78_MAX_SAMPLES) s->samples[s->sample_count++] = (int16_t)out;
        }
    }
}

// ---------------------------------------------------------------------------
// Memory

// What MARIA's DMA sees: RAM and cartridge only.
static uint8_t dma_read(const a78 *s, uint16_t a) {
    if (a >= s->rom_base) return s->rom[(a - s->rom_base) % s->rom_size];
    if (a >= 0x1800 && a < 0x2800) return s->ram[a - 0x1800];
    if (a >= 0x2800 && a < 0x4000) return s->ram[0x800 + (a & 0x7FF)];
    if ((a & 0xFF00) <= 0x0100 && (a & 0xFF) >= 0x40) return s->ram[0x800 + a];
    return 0;
}

static void slow_access(a78 *s) {
    // TIA and RIOT run at 1.19 MHz: every access costs half a cycle more
    if ((s->slow_half ^= 1) == 0) s->cpu.cyc++;
}

static uint8_t riot_read(a78 *s, uint16_t a) {
    switch (a & 0x1F) {
    case 0x00: {
        uint8_t in = 0xFF;
        if (s->inputs & A78_RIGHT) in &= (uint8_t)~0x80;
        if (s->inputs & A78_LEFT) in &= (uint8_t)~0x40;
        if (s->inputs & A78_DOWN) in &= (uint8_t)~0x20;
        if (s->inputs & A78_UP) in &= (uint8_t)~0x10;
        return (uint8_t)((in & ~s->swacnt) | (s->swcha_out & s->swacnt));
    }
    case 0x01: return s->swacnt;
    case 0x02: {
        uint8_t in = 0x3F;  // both difficulty switches at B (bits 6, 7 clear)
        if (s->inputs & A78_RESET) in &= (uint8_t)~0x01;
        if (s->inputs & A78_SELECT) in &= (uint8_t)~0x02;
        if (s->inputs & A78_PAUSE) in &= (uint8_t)~0x08;
        return (uint8_t)((in & ~s->swbcnt) | (s->swchb_out & s->swbcnt));
    }
    case 0x03: return s->swbcnt;
    case 0x04: case 0x06: case 0x0C: case 0x0E: {
        unsigned long t = s->cpu.cyc - s->timer_start;
        unsigned long ticks = t >> s->timer_shift;
        if (ticks <= s->timer_value) return (uint8_t)(s->timer_value - ticks);
        s->timer_irq_seen = 1;
        unsigned long after = t - ((unsigned long)(s->timer_value + 1) << s->timer_shift);
        return (uint8_t)(0xFF - (after & 0xFF));
    }
    case 0x05: case 0x07: case 0x0D: case 0x0F: {
        unsigned long t = s->cpu.cyc - s->timer_start;
        return ((t >> s->timer_shift) > s->timer_value) ? 0x80 : 0x00;
    }
    }
    return 0;
}

static void riot_write(a78 *s, uint16_t a, uint8_t v) {
    if ((a & 0x14) == 0x14) {
        static const int shifts[4] = {0, 3, 6, 10};
        s->timer_shift = shifts[a & 3];
        s->timer_value = v;
        s->timer_start = s->cpu.cyc;
        return;
    }
    switch (a & 0x1F) {
    case 0x00: s->swcha_out = v; break;
    case 0x01: s->swacnt = v; break;
    case 0x02: s->swchb_out = v; break;
    case 0x03: s->swbcnt = v; break;
    }
}

static uint8_t tia_read(a78 *s, uint16_t a) {
    switch (a & 0x0F) {
    case 0x08: return (s->inputs & A78_B2) ? 0x80 : 0x00;   // INPT0: right button
    case 0x09: return (s->inputs & A78_B1) ? 0x80 : 0x00;   // INPT1: left button
    case 0x0C: return (s->inputs & (A78_B1 | A78_B2)) ? 0x00 : 0x80;  // INPT4: fire (one-button)
    case 0x0D: return 0x80;
    }
    return 0;
}

static void wsync(a78 *s) {
    if (s->cpu.cyc < s->line_end) s->cpu.cyc = s->line_end;
}

static void tia_write(a78 *s, uint16_t a, uint8_t v) {
    a &= 0x1F;
    if (a == 0x02) { wsync(s); return; }
    if (a >= 0x15 && a <= 0x1A) {
        snd_catch_up(s);
        int ch = (a - 0x15) & 1;
        if (a <= 0x16) s->audc[ch] = v & 0x0F;
        else if (a <= 0x18) s->audf[ch] = v & 0x1F;
        else s->audv[ch] = v & 0x0F;
        snd_update_div(s, ch);
    }
}

static uint8_t bus_read(void *u, uint16_t a) {
    a78 *s = (a78 *)u;
    if (a >= s->rom_base) return s->rom[(a - s->rom_base) % s->rom_size];
    if (a < 0x0400) {
        uint16_t lo = a & 0xFF;
        if (a < 0x0200) {
            if (lo < 0x20) { slow_access(s); return tia_read(s, lo); }
            if (lo < 0x40) {
                if (lo == 0x20 + R_MSTAT) return s->maria[R_MSTAT];
                return s->maria[lo - 0x20];
            }
            return s->ram[0x800 + a];
        }
        if (a >= 0x0280 && a < 0x0300) { slow_access(s); return riot_read(s, a); }
        return 0;
    }
    if (a >= 0x0480 && a < 0x0500) return s->riot_ram[a & 0x7F];
    if (a >= 0x1800 && a < 0x2800) return s->ram[a - 0x1800];
    if (a >= 0x2800 && a < 0x4000) return s->ram[0x800 + (a & 0x7FF)];
    return 0;
}

static void bus_write(void *u, uint16_t a, uint8_t v) {
    a78 *s = (a78 *)u;
    if (a >= s->rom_base) return;
    if (a < 0x0400) {
        uint16_t lo = a & 0xFF;
        if (a < 0x0200) {
            if (lo < 0x20) { slow_access(s); tia_write(s, lo, v); return; }
            if (lo < 0x40) {
                int r = lo - 0x20;
                if (r == R_WSYNC) { wsync(s); return; }
                if (r == R_MSTAT) return;
                s->maria[r] = v;
                return;
            }
            s->ram[0x800 + a] = v;
            return;
        }
        if (a >= 0x0280 && a < 0x0300) { slow_access(s); riot_write(s, a, v); }
        return;
    }
    if (a >= 0x0480 && a < 0x0500) { s->riot_ram[a & 0x7F] = v; return; }
    if (a >= 0x1800 && a < 0x2800) { s->ram[a - 0x1800] = v; return; }
    if (a >= 0x2800 && a < 0x4000) s->ram[0x800 + (a & 0x7FF)] = v;
}

// ---------------------------------------------------------------------------
// MARIA

static uint32_t color_of(const a78 *s, int d) {
    return palette[(d & 3) ? s->maria[d & 0x1F] : s->maria[R_BACKGRND]];
}

static void output_line(a78 *s, int row) {
    uint32_t *out = s->frame + row * A78_W;
    int rmode = s->maria[R_CTRL] & 3;
    const uint8_t *lr = s->line_ram;
    if (rmode == 2) {
        for (int i = 0; i < 160; i++) {
            uint8_t e = lr[i];
            out[2 * i] = color_of(s, (e & 16) | ((e & 8) >> 3) | (e & 2));
            out[2 * i + 1] = color_of(s, (e & 16) | ((e & 4) >> 2) | ((e & 1) << 1));
        }
    } else if (rmode == 3) {
        for (int i = 0; i < 160; i++) {
            uint8_t e = lr[i];
            out[2 * i] = color_of(s, e & 30);
            out[2 * i + 1] = color_of(s, (e & 28) | ((e & 1) << 1));
        }
    } else {
        for (int i = 0; i < 160; i++) out[2 * i] = out[2 * i + 1] = color_of(s, lr[i]);
    }
}

static void fill_line(a78 *s, int row) {
    uint32_t c = palette[s->maria[R_BACKGRND]];
    uint32_t *out = s->frame + row * A78_W;
    for (int x = 0; x < A78_W; x++) out[x] = c;
}

typedef struct {
    uint8_t pal;
    uint8_t hpos;
} cellpos;

static void store_cell1(a78 *s, cellpos *c, uint8_t data) {
    if (c->hpos < 160) {
        if (data) s->line_ram[c->hpos] = (uint8_t)(c->pal | data);
        else if (s->maria[R_CTRL] & 4) s->line_ram[c->hpos] = 0;
    }
    c->hpos++;
}

static void store_cell2(a78 *s, cellpos *c, uint8_t high, uint8_t low) {
    if (c->hpos < 160) {
        if (low || high) s->line_ram[c->hpos] = (uint8_t)((c->pal & 16) | high | low);
        else if (s->maria[R_CTRL] & 4) s->line_ram[c->hpos] = 0;
    }
    c->hpos++;
}

static int holey(const a78 *s, uint16_t pp) {
    if (!(pp & 0x8000)) return 0;
    return (s->h16 && (pp & 0x1000)) || (s->h8 && (pp & 0x0800));
}

static void store_graphic(a78 *s, cellpos *c, uint16_t pp) {
    if (holey(s, pp)) {
        c->hpos = (uint8_t)(c->hpos + (s->wmode ? 2 : 4));
        return;
    }
    uint8_t d = dma_read(s, pp);
    if (s->wmode) {
        store_cell2(s, c, d & 12, (d & 192) >> 6);
        store_cell2(s, c, (d & 48) >> 4, (d & 3) << 2);
    } else {
        store_cell1(s, c, (d & 192) >> 6);
        store_cell1(s, c, (d & 48) >> 4);
        store_cell1(s, c, (d & 12) >> 2);
        store_cell1(s, c, d & 3);
    }
}

static void load_dll_entry(a78 *s, int *nmi) {
    uint8_t e = dma_read(s, s->dpp);
    s->h8 = (e & 0x20) != 0;
    s->h16 = (e & 0x40) != 0;
    s->zone_offset = e & 0x0F;
    if (e & 0x80) *nmi = 1;
}

// Builds line RAM for the current zone line. Returns MARIA cycles used.
static int store_line_ram(a78 *s) {
    int cycles = 0;
    memset(s->line_ram, 0, sizeof s->line_ram);
    uint16_t dp = (uint16_t)(dma_read(s, (uint16_t)(s->dpp + 1)) << 8 | dma_read(s, (uint16_t)(s->dpp + 2)));
    for (int headers = 0; headers < 128 && cycles < 420; headers++) {
        uint8_t mode = dma_read(s, (uint16_t)(dp + 1));
        if (!(mode & 0x5F)) break;
        cellpos c;
        uint8_t lo = dma_read(s, dp), hi = dma_read(s, (uint16_t)(dp + 2));
        int width, indirect = 0;
        if (mode & 0x1F) {
            cycles += 8;
            c.pal = (uint8_t)((mode & 0xE0) >> 3);
            c.hpos = dma_read(s, (uint16_t)(dp + 3));
            width = ((~mode) & 31) + 1;
            dp = (uint16_t)(dp + 4);
        } else {
            cycles += 10;
            uint8_t pw = dma_read(s, (uint16_t)(dp + 3));
            c.pal = (uint8_t)((pw & 0xE0) >> 3);
            c.hpos = dma_read(s, (uint16_t)(dp + 4));
            indirect = (mode & 0x20) != 0;
            s->wmode = (mode & 0x80) != 0;
            int w = pw & 31;
            width = w == 0 ? 32 : ((~w) & 31) + 1;
            dp = (uint16_t)(dp + 5);
        }
        if (!indirect) {
            uint16_t pp = (uint16_t)(((hi + s->zone_offset) & 0xFF) << 8 | lo);
            for (int i = 0; i < width; i++) {
                cycles += 3;
                store_graphic(s, &c, pp++);
            }
        } else {
            int two = (s->maria[R_CTRL] & 0x10) != 0;
            uint16_t base = (uint16_t)(hi << 8 | lo);
            for (int i = 0; i < width; i++) {
                cycles += 3;
                uint8_t ch = dma_read(s, base++);
                uint16_t pp = (uint16_t)(((s->maria[R_CHARBASE] + s->zone_offset) & 0xFF) << 8 | ch);
                cycles += 3;
                store_graphic(s, &c, pp);
                if (two) {
                    cycles += 3;
                    store_graphic(s, &c, (uint16_t)(pp + 1));
                }
            }
        }
    }
    return cycles;
}

// One line of DMA. Returns MARIA cycles taken (4 per CPU cycle); sets *nmi
// when a display-list interrupt is due at the end of it.
static int maria_line(a78 *s, int line, int *nmi) {
    int cycles = 31;
    if (line == DMA_TOP) {
        cycles += 16;
        s->dpp = (uint16_t)(s->maria[R_DPPH] << 8 | s->maria[R_DPPL]);
        load_dll_entry(s, nmi);
        s->dma_active = 1;
    } else if (!s->dma_active) {
        return 0;
    } else if (line >= VIS_TOP && line < VIS_TOP + A78_H) {
        output_line(s, line - VIS_TOP);
    }
    if (line != DMA_BOTTOM) {
        cycles += store_line_ram(s);
        if (--s->zone_offset < 0) {
            s->dpp = (uint16_t)(s->dpp + 3);
            load_dll_entry(s, nmi);
        }
    }
    return cycles;
}

// ---------------------------------------------------------------------------
// Recompiled-code hooks

static void hook_fallback(m6502 *z) {
    a78 *s = (a78 *)z->userdata;
    if (!z->jammed) {
        s->interp_steps++;
        s->missed[z->pc >> 3] |= (uint8_t)(1 << (z->pc & 7));
    }
    m6502_step(z);
}
static int hook_bank(m6502 *z) { (void)z; return 0; }
static void hook_irq(m6502 *z) { m6502_take_interrupts(z); }

static int fetch_code(void *user, int bank, uint16_t a) {
    (void)bank;
    a78 *s = (a78 *)user;
    if (a >= s->rom_base) return s->rom[(a - s->rom_base) % s->rom_size];
    return -1;
}

// ---------------------------------------------------------------------------

a78 *a78_create(const uint8_t *img, int size, const char **error) {
    static int tables;
    if (!tables) { build_palette(); build_polys(); tables = 1; }
    if (size >= 128 && memcmp(img + 1, "ATARI7800", 9) == 0) { img += 128; size -= 128; }
    if (size != 0x2000 && size != 0x4000 && size != 0x8000 && size != 0xC000) {
        *error = size > 0xC000 ? "Bank-switched cartridges aren't supported yet"
                               : "This doesn't look like a 7800 cartridge";
        return NULL;
    }
    a78 *s = (a78 *)calloc(1, sizeof *s);
    if (!s) { *error = "Out of memory"; return NULL; }
    s->rom = (uint8_t *)malloc((size_t)size);
    s->missed = (uint8_t *)calloc(0x2000, 1);
    if (!s->rom || !s->missed) { free(s->rom); free(s->missed); free(s); *error = "Out of memory"; return NULL; }
    memcpy(s->rom, img, (size_t)size);
    s->rom_size = size;
    // 8 and 16 KB images sit at $C000 (8 KB mirrored); bigger ones end at $FFFF
    s->rom_base = (uint16_t)(size <= 0x4000 ? 0xC000 : 0x10000 - size);
    return s;
}

void a78_destroy(a78 *s) {
    if (!s) return;
    pg_native_free(&s->native);
    free(s->rom);
    free(s->missed);
    free(s);
}

void a78_reset(a78 *s) {
    memset(s->ram, 0, sizeof s->ram);
    memset(s->riot_ram, 0, sizeof s->riot_ram);
    memset(s->maria, 0, sizeof s->maria);
    memset(s->line_ram, 0, sizeof s->line_ram);
    s->maria[R_CTRL] = 0x7F;  // DMA off until the game sets it up
    s->maria[R_MSTAT] = 0x80;
    s->dma_active = 0;
    s->wmode = 0;
    s->swcha_out = s->swacnt = s->swchb_out = s->swbcnt = 0;
    s->timer_start = 0;
    s->timer_shift = 10;
    s->timer_value = 0;
    memset(s->audc, 0, sizeof s->audc);
    memset(s->audf, 0, sizeof s->audf);
    memset(s->audv, 0, sizeof s->audv);
    memset(s->div_cnt, 0, sizeof s->div_cnt);
    memset(s->div_max, 0, sizeof s->div_max);
    memset(s->outvol, 0, sizeof s->outvol);
    s->slow_half = 0;
    s->frames = 0;
    memset(&s->cpu, 0, sizeof s->cpu);
    s->cpu.read_byte = bus_read;
    s->cpu.write_byte = bus_write;
    s->cpu.userdata = s;
    m6502_init(&s->cpu);
    s->cpu.cyc = 0;
    s->next_line_start = 0;
    s->snd_next_tick = 0;
    s->sample_clock = 0;
    s->acc = 0;
    s->acc_n = 0;
    s->dc_prev_in = s->dc_prev_out = 0;
    for (int i = 0; i < A78_W * A78_H; i++) s->frame[i] = 0xFF000000u;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int a78_recompile(a78 *s, const uint32_t *extra, int extra_count) {
    pg_native_free(&s->native);
    s->native_ok = 0;
    int count = 3 + (extra_count > 0 ? extra_count : 0);
    uint32_t *entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)count);
    if (!entries) { snprintf(s->status_text, sizeof s->status_text, "Out of memory"); return 0; }
    entries[0] = (uint32_t)(fetch_code(s, 0, 0xFFFC) | (fetch_code(s, 0, 0xFFFD) << 8));  // reset
    entries[1] = (uint32_t)(fetch_code(s, 0, 0xFFFA) | (fetch_code(s, 0, 0xFFFB) << 8));  // NMI (display lists)
    entries[2] = (uint32_t)(fetch_code(s, 0, 0xFFFE) | (fetch_code(s, 0, 0xFFFF) << 8));  // IRQ/BRK
    for (int i = 0; i < extra_count; i++) entries[3 + i] = extra[i];

    pg_m6502_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.fetch = fetch_code;
    cfg.user = s;
    cfg.entries = entries;
    cfg.entry_count = count;
    // Stop on the exact instruction where a line's budget runs out, as the
    // interpreter does; display-list interrupts and WSYNC depend on it.
    cfg.check_every_instruction = 1;
    double t0 = now_ms();
    pg_recomp_result res;
    int rc = pg_m6502_recompile(&cfg, &res);
    free(entries);
    if (rc) { snprintf(s->status_text, sizeof s->status_text, "Recompiler failed; using the interpreter"); return 0; }
    double t1 = now_ms();
    pg_native_hooks hooks = {(void *)hook_fallback, (void *)hook_bank, (void *)hook_irq};
    extern const char pg_m6502rt_text[];
    rc = pg_native_build(&s->native, pg_m6502rt_text, pg_m6502_prelude, res.source, &hooks);
    double t2 = now_ms();
    s->translated = res.instructions;
    free(res.source);
    if (rc) {
        snprintf(s->status_text, sizeof s->status_text, "Native build failed, using the interpreter: %s", s->native.error);
        return 0;
    }
    s->native_ok = 1;
    snprintf(s->status_text, sizeof s->status_text, "Recompiled %d instructions (%.0f ms) and compiled them (%.0f ms)",
             res.instructions, t1 - t0, t2 - t1);
    return 1;
}

void a78_set_inputs(a78 *s, uint16_t bits) {
    if ((bits & (A78_LEFT | A78_RIGHT)) == (A78_LEFT | A78_RIGHT)) bits &= (uint16_t)~(A78_LEFT | A78_RIGHT);
    if ((bits & (A78_UP | A78_DOWN)) == (A78_UP | A78_DOWN)) bits &= (uint16_t)~(A78_UP | A78_DOWN);
    s->inputs = bits;
}

static void run_cpu(a78 *s, unsigned long until) {
    m6502 *z = &s->cpu;
    if (s->native_ok) ((m6502_run_fn)s->native.run)(z, until);
    else while (z->cyc < until) m6502_step(z);
}

int a78_run_frame(a78 *s, uint32_t *pixels, int16_t *audio) {
    s->sample_count = 0;
    for (int line = 0; line < LINES; line++) {
        s->line = line;
        unsigned long start = s->next_line_start;
        unsigned long end = start + ((line & 1) ? 114 : 113);
        s->line_end = end;
        s->next_line_start = end;
        if (line == DMA_TOP) s->maria[R_MSTAT] = 0x00;
        if (line == DMA_BOTTOM + 1) { s->maria[R_MSTAT] = 0x80; s->dma_active = 0; }

        run_cpu(s, start + DMA_START);
        int nmi = 0, cycles = 0;
        if ((s->maria[R_CTRL] & 0x60) == 0x40 && line >= DMA_TOP && line <= DMA_BOTTOM) {
            cycles = maria_line(s, line, &nmi);
        } else if (line >= VIS_TOP && line < VIS_TOP + A78_H) {
            fill_line(s, line - VIS_TOP);
        }
        if (cycles && s->cpu.cyc < end) s->cpu.cyc += (unsigned long)(cycles + 3) / 4;
        if (nmi) s->cpu.nmi_pending = 1;
        run_cpu(s, end);
    }
    snd_catch_up(s);
    s->frames++;
    memcpy(pixels, s->frame, sizeof(uint32_t) * A78_W * A78_H);
    memcpy(audio, s->samples, sizeof(int16_t) * (size_t)s->sample_count);
    return s->sample_count;
}

int a78_take_missed(a78 *s, uint32_t *out, int max) {
    int c = 0;
    for (uint32_t k = 0; k < 0x10000 && c < max; k++)
        if (s->missed[k >> 3] & (1 << (k & 7))) out[c++] = k;
    return c;
}

uint8_t a78_peek(a78 *s, uint32_t a) {
    if (a >= 0x1800 && a < 0x2800) return s->ram[a - 0x1800];
    if (a >= 0x2800 && a < 0x4000) return s->ram[0x800 + (a & 0x7FF)];
    if ((a & 0xFF00) <= 0x0100 && (a & 0xFF) >= 0x40) return s->ram[0x800 + a];
    if (a >= 0x0480 && a < 0x0500) return s->riot_ram[a & 0x7F];
    return 0;
}
