// Sega Master System. See sms.h.
#define _POSIX_C_SOURCE 200809L
#include "sms.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/z80recomp.h"

#define CPU_HZ 3579545.0
#define LINES 262
#define CYCLES_PER_LINE 228
#define ACTIVE_LINES 192
#define PSG_DIV 16

// ---------------------------------------------------------------------------
// Memory

static int rom_index(const sms *s, int bank, uint16_t a) {
    return (bank % s->banks) * 0x4000 + (a & 0x3FFF);
}

static uint8_t mem_read(void *u, uint16_t a) {
    sms *s = (sms *)u;
    if (a < 0x0400) return s->rom[a];
    if (a < 0x4000) return s->rom[rom_index(s, s->mapper[1], a)];
    if (a < 0x8000) return s->rom[rom_index(s, s->mapper[2], a)];
    if (a < 0xC000) {
        if (s->mapper[0] & 0x08) return s->cart_ram[((s->mapper[0] & 0x04) ? 0x4000 : 0) + (a & 0x3FFF)];
        return s->rom[rom_index(s, s->mapper[3], a)];
    }
    return s->ram[a & 0x1FFF];
}

static void mem_write(void *u, uint16_t a, uint8_t v) {
    sms *s = (sms *)u;
    if (a >= 0xC000) {
        s->ram[a & 0x1FFF] = v;
        if (a >= 0xFFFC) {
            s->mapper[a - 0xFFFC] = v;
            if ((a == 0xFFFD && v != 0) || (a == 0xFFFE && v != 1)) s->slots_moved = 1;
        }
        return;
    }
    if (a >= 0x8000 && (s->mapper[0] & 0x08))
        s->cart_ram[((s->mapper[0] & 0x04) ? 0x4000 : 0) + (a & 0x3FFF)] = v;
}

// ---------------------------------------------------------------------------
// Interrupts. The VDP's IRQ output is a level. It is raised only at line
// boundaries (between CPU slices) and lowered as soon as the cause goes away,
// so the native and interpreted paths see it at the same instruction.

static int irq_level(const sms *s) {
    return ((s->status & 0x80) && (s->reg[1] & 0x20)) || (s->line_flag && (s->reg[0] & 0x10));
}

static void lower_irq_if_clear(sms *s) {
    if (!irq_level(s)) s->cpu.int_pending = 0;
}

// ---------------------------------------------------------------------------
// Sound: the PSG runs lazily, caught up to the CPU on each write and at the
// end of the frame.

static void psg_catch_up(sms *s) {
    unsigned long now = s->cpu.cyc;
    const double step = CPU_HZ / SMS_AUDIO_RATE;
    while (s->psg_next_tick <= now) {
        s->acc += pg_sn76489_tick(&s->psg);
        s->acc_n++;
        s->psg_next_tick += PSG_DIV;
        if ((double)s->psg_next_tick >= s->sample_clock) {
            s->sample_clock += step;
            float in = s->acc_n ? (float)s->acc / (float)s->acc_n : 0.0f;
            s->acc = 0;
            s->acc_n = 0;
            float out = in - s->dc_prev_in + 0.995f * s->dc_prev_out;
            s->dc_prev_in = in;
            s->dc_prev_out = out;
            float v = out * 0.9f;
            if (v > 32767.0f) v = 32767.0f;
            if (v < -32768.0f) v = -32768.0f;
            if (s->sample_count < SMS_MAX_SAMPLES) s->samples[s->sample_count++] = (int16_t)v;
        }
    }
}

// ---------------------------------------------------------------------------
// VDP ports

static uint8_t v_counter(const sms *s) {
    int l = s->line;
    return (uint8_t)(l <= 0xDA ? l : l - 6);
}

static uint8_t h_counter(const sms *s) {
    unsigned long line_start = s->frame_start + (unsigned long)s->line * CYCLES_PER_LINE;
    unsigned long c = s->cpu.cyc > line_start ? s->cpu.cyc - line_start : 0;
    if (c >= CYCLES_PER_LINE) c = CYCLES_PER_LINE - 1;
    return (uint8_t)((c * 342 / CYCLES_PER_LINE) >> 1);
}

static void vdp_control(sms *s, uint8_t v) {
    if (!s->latch) {
        s->addr = (uint16_t)((s->addr & 0x3F00) | v);
        s->latch = 1;
        return;
    }
    s->latch = 0;
    s->code = v >> 6;
    s->addr = (uint16_t)((s->addr & 0x00FF) | ((v & 0x3F) << 8));
    if (s->code == 0) {
        s->read_buf = s->vram[s->addr & 0x3FFF];
        s->addr = (s->addr + 1) & 0x3FFF;
    } else if (s->code == 2) {
        s->reg[v & 0x0F] = (uint8_t)(s->addr & 0xFF);
        lower_irq_if_clear(s);
    }
}

static void vdp_data_write(sms *s, uint8_t v) {
    s->latch = 0;
    if (s->code == 3) s->cram[s->addr & 0x1F] = v & 0x3F;
    else s->vram[s->addr & 0x3FFF] = v;
    s->read_buf = v;
    s->addr = (s->addr + 1) & 0x3FFF;
}

static uint8_t vdp_data_read(sms *s) {
    s->latch = 0;
    uint8_t r = s->read_buf;
    s->read_buf = s->vram[s->addr & 0x3FFF];
    s->addr = (s->addr + 1) & 0x3FFF;
    return r;
}

static uint8_t vdp_status(sms *s) {
    uint8_t r = s->status | 0x1F;
    s->status = 0;
    s->line_flag = 0;
    s->latch = 0;
    lower_irq_if_clear(s);
    return r;
}

static uint8_t port_in(z80 *z, uint8_t port) {
    sms *s = (sms *)z->userdata;
    switch (port & 0xC1) {
    case 0x40: return v_counter(s);
    case 0x41: return h_counter(s);
    case 0x80: return vdp_data_read(s);
    case 0x81: return vdp_status(s);
    case 0xC0: {
        uint8_t in = s->inputs;
        uint8_t r = 0xFF;
        if (in & SMS_UP) r &= (uint8_t)~0x01;
        if (in & SMS_DOWN) r &= (uint8_t)~0x02;
        if (in & SMS_LEFT) r &= (uint8_t)~0x04;
        if (in & SMS_RIGHT) r &= (uint8_t)~0x08;
        if (in & SMS_B1) r &= (uint8_t)~0x10;
        if (in & SMS_B2) r &= (uint8_t)~0x20;
        return r;
    }
    case 0xC1: {
        // pad 2 unplugged; TH lines read back what the CPU drives (export console)
        uint8_t r = 0x3F;
        if (s->inputs & SMS_RESET) r &= (uint8_t)~0x10;
        int th_a = (s->io_ctrl & 0x02) ? (s->io_ctrl >> 5) & 1 : 1;
        int th_b = (s->io_ctrl & 0x08) ? (s->io_ctrl >> 7) & 1 : 1;
        return (uint8_t)(r | th_a << 6 | th_b << 7);
    }
    }
    return 0xFF;
}

static void port_out(z80 *z, uint8_t port, uint8_t v) {
    sms *s = (sms *)z->userdata;
    switch (port & 0xC1) {
    case 0x01: s->io_ctrl = v; break;
    case 0x40: case 0x41:
        psg_catch_up(s);
        pg_sn76489_write(&s->psg, v);
        break;
    case 0x80: vdp_data_write(s, v); break;
    case 0x81: vdp_control(s, v); break;
    }
}

// ---------------------------------------------------------------------------
// Rendering (mode 4)

static uint32_t color_of(const sms *s, int index) {
    uint8_t c = s->cram[index & 0x1F];
    uint32_t r = (uint32_t)(c & 3) * 85, g = (uint32_t)((c >> 2) & 3) * 85, b = (uint32_t)((c >> 4) & 3) * 85;
    return 0xFF000000u | r << 16 | g << 8 | b;
}

static int pattern_pixel(const uint8_t *row, int x) {
    int bit = 7 - x;
    return ((row[0] >> bit) & 1) | (((row[1] >> bit) & 1) << 1) | (((row[2] >> bit) & 1) << 2) |
           (((row[3] >> bit) & 1) << 3);
}

static void render_line(sms *s, int y) {
    uint32_t *out = s->frame + y * SMS_W;
    int backdrop = 16 + (s->reg[7] & 0x0F);
    if (!(s->reg[1] & 0x40)) {
        uint32_t c = color_of(s, backdrop);
        for (int x = 0; x < SMS_W; x++) out[x] = c;
        return;
    }
    uint8_t line_col[SMS_W];
    uint8_t bg_pri[SMS_W];
    uint16_t nt = (uint16_t)((s->reg[2] & 0x0E) << 10);
    int hscroll = ((s->reg[0] & 0x40) && y < 16) ? 0 : s->reg[8];
    for (int x = 0; x < SMS_W; x++) {
        int vs = ((s->reg[0] & 0x80) && x >= 192) ? 0 : s->vscroll_latch;
        int row = (y + vs) % 224;
        int bx = (x - hscroll) & 0xFF;
        uint16_t ea = (uint16_t)(nt + ((row >> 3) * 32 + (bx >> 3)) * 2);
        uint16_t e = (uint16_t)(s->vram[ea & 0x3FFF] | s->vram[(ea + 1) & 0x3FFF] << 8);
        int ty = row & 7, tx = bx & 7;
        if (e & 0x400) ty = 7 - ty;
        if (e & 0x200) tx = 7 - tx;
        const uint8_t *pat = &s->vram[((e & 0x1FF) * 32 + ty * 4) & 0x3FFF];
        int c = pattern_pixel(pat, tx);
        line_col[x] = (uint8_t)(c + ((e & 0x800) ? 16 : 0));
        bg_pri[x] = (e & 0x1000) && c != 0;
    }

    // sprites
    uint8_t spr_drawn[SMS_W];
    memset(spr_drawn, 0, sizeof spr_drawn);
    uint16_t sat = (uint16_t)((s->reg[5] & 0x7E) << 7);
    int tall = (s->reg[1] & 0x02) != 0;
    int zoom = (s->reg[1] & 0x01) ? 2 : 1;
    int h = (tall ? 16 : 8) * zoom;
    uint16_t base = (s->reg[6] & 0x04) ? 0x2000 : 0;
    int count = 0;
    for (int i = 0; i < 64; i++) {
        int sy = s->vram[sat + i];
        if (sy == 0xD0) break;
        sy += 1;
        if (sy > 0xF0) sy -= 256;
        int r = y - sy;
        if (r < 0 || r >= h) continue;
        if (++count > 8) { s->status |= 0x40; break; }
        int sx = s->vram[sat + 0x80 + i * 2];
        int n = s->vram[sat + 0x81 + i * 2];
        if (s->reg[0] & 0x08) sx -= 8;
        if (tall) n &= 0xFE;
        r /= zoom;
        const uint8_t *pat = &s->vram[(base + (n + (r >> 3)) * 32 + (r & 7) * 4) & 0x3FFF];
        for (int px = 0; px < 8 * zoom; px++) {
            int x = sx + px;
            if (x < 0 || x >= SMS_W) continue;
            int c = pattern_pixel(pat, px / zoom);
            if (!c) continue;
            if (spr_drawn[x]) { s->status |= 0x20; continue; }
            spr_drawn[x] = 1;
            if (!bg_pri[x]) line_col[x] = (uint8_t)(16 + c);
        }
    }
    for (int x = 0; x < SMS_W; x++) out[x] = color_of(s, line_col[x]);
    if (s->reg[0] & 0x20) {
        uint32_t c = color_of(s, backdrop);
        for (int x = 0; x < 8; x++) out[x] = c;
    }
}

// ---------------------------------------------------------------------------
// Recompiled-code hooks

// Bank id the recompiler would use for the code at pc, or -1 when the code
// there is not cartridge ROM as built.
static long key_for(const sms *s, uint16_t pc) {
    if (pc < 0x8000) return s->slots_moved ? -1 : pc;
    if (pc < 0xC000) return (s->mapper[0] & 0x08) ? -1 : (long)PG_KEY(s->mapper[3] % s->banks + 1, pc);
    return -1;
}

static void hook_fallback(z80 *z) {
    sms *s = (sms *)z->userdata;
    if (!z->halted) {
        s->interp_steps++;
        long k = key_for(s, z->pc);
        if (k >= 0) s->missed[k >> 3] |= (uint8_t)(1 << (k & 7));
    }
    z80_step(z);
}

static int hook_bank(z80 *z) {
    sms *s = (sms *)z->userdata;
    // cartridge RAM paged in: a bank number with no translated code
    if (s->mapper[0] & 0x08) return s->banks;
    return s->mapper[3] % s->banks;
}

static void hook_irq(z80 *z) { z80_take_interrupts(z); }

static int fetch_code(void *user, int bank, uint16_t a) {
    sms *s = (sms *)user;
    if (a < 0x0400) return s->rom[a];
    if (a < 0x4000) return s->rom[rom_index(s, 0, a)];
    if (a < 0x8000) return s->rom[rom_index(s, 1, a)];
    if (a < 0xC000) return s->rom[rom_index(s, bank, a)];
    return -1;
}

// ---------------------------------------------------------------------------

sms *sms_create(const uint8_t *img, int size, const char **error) {
    if (size % 0x4000 == 512) { img += 512; size -= 512; }
    if (size < 0x2000) { *error = "The file is too small to be a Master System cartridge"; return NULL; }
    if (size > 0x100000) { *error = "Cartridges over 1 MB aren't supported"; return NULL; }
    sms *s = (sms *)calloc(1, sizeof *s);
    if (!s) { *error = "Out of memory"; return NULL; }
    int padded = (size + 0x3FFF) & ~0x3FFF;
    s->rom = (uint8_t *)malloc((size_t)padded);
    if (!s->rom) { free(s); *error = "Out of memory"; return NULL; }
    // small images mirror to fill a bank
    for (int i = 0; i < padded; i++) s->rom[i] = img[i % size];
    s->rom_size = padded;
    s->banks = padded / 0x4000;
    s->missed = (uint8_t *)calloc((size_t)(s->banks + 1) << 13, 1);
    if (!s->missed) { free(s->rom); free(s); *error = "Out of memory"; return NULL; }
    return s;
}

void sms_destroy(sms *s) {
    if (!s) return;
    pg_z80_native_free(&s->native);
    free(s->rom);
    free(s->missed);
    free(s);
}

void sms_reset(sms *s) {
    memset(s->ram, 0, sizeof s->ram);
    memset(s->vram, 0, sizeof s->vram);
    memset(s->cram, 0, sizeof s->cram);
    memset(s->reg, 0, sizeof s->reg);
    s->mapper[0] = 0;
    s->mapper[1] = 0;
    s->mapper[2] = 1;
    s->mapper[3] = 2;
    s->slots_moved = 0;
    s->addr = 0;
    s->code = s->latch = s->read_buf = 0;
    s->status = 0;
    s->line_flag = 0;
    s->line_counter = 0xFF;
    s->io_ctrl = 0xFF;
    s->reg[10] = 0xFF;
    pg_sn76489_init_sega(&s->psg);
    memset(&s->cpu, 0, sizeof s->cpu);
    z80_init(&s->cpu);  // clears the callbacks, so set them after
    s->cpu.read_byte = mem_read;
    s->cpu.write_byte = mem_write;
    s->cpu.port_in = port_in;
    s->cpu.port_out = port_out;
    s->cpu.userdata = s;
    s->cpu.int_data = 0xFF;
    s->frame_start = s->cpu.cyc;
    s->psg_next_tick = s->cpu.cyc;
    s->sample_clock = (double)s->cpu.cyc;
    s->acc = 0;
    s->acc_n = 0;
    s->dc_prev_in = s->dc_prev_out = 0;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int sms_recompile(sms *s, const uint32_t *extra, int extra_count) {
    pg_z80_native_free(&s->native);
    s->native_ok = 0;
    int count = 3 + (extra_count > 0 ? extra_count : 0);
    uint32_t *entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)count);
    if (!entries) { snprintf(s->status_text, sizeof s->status_text, "Out of memory"); return 0; }
    entries[0] = 0x0000;  // reset
    entries[1] = 0x0038;  // IM 1 (VDP interrupts)
    entries[2] = 0x0066;  // NMI (pause button)
    for (int i = 0; i < extra_count; i++) entries[3 + i] = extra[i];

    pg_window win = {0x8000, 0xBFFF, s->banks};
    pg_recomp_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.fetch = fetch_code;
    cfg.user = s;
    cfg.window = &win;
    cfg.entries = entries;
    cfg.entry_count = count;
    // Stop on the exact instruction where a line's budget runs out, and take
    // interrupts where the interpreter would; raster effects depend on both.
    cfg.check_every_instruction = 1;
    cfg.irq_every_instruction = 1;
    cfg.bank_write_lo = 0xFFFC;  // Sega mapper registers

    double t0 = now_ms();
    pg_recomp_result res;
    int rc = pg_z80_recompile(&cfg, &res);
    free(entries);
    if (rc) { snprintf(s->status_text, sizeof s->status_text, "Recompiler failed; using the interpreter"); return 0; }
    double t1 = now_ms();
    pg_z80_hooks hooks = {hook_fallback, hook_bank, hook_irq};
    rc = pg_z80_native_build(&s->native, res.source, &hooks);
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

void sms_set_inputs(sms *s, uint8_t bits) {
    if ((bits & (SMS_LEFT | SMS_RIGHT)) == (SMS_LEFT | SMS_RIGHT)) bits &= (uint8_t)~(SMS_LEFT | SMS_RIGHT);
    if ((bits & (SMS_UP | SMS_DOWN)) == (SMS_UP | SMS_DOWN)) bits &= (uint8_t)~(SMS_UP | SMS_DOWN);
    s->inputs = bits;
}

static void run_cpu(sms *s, unsigned long until) {
    z80 *z = &s->cpu;
    if (s->native_ok && !s->slots_moved) {
        ((pg_run_fn)s->native.run)(z, until);
    } else {
        // Same as the native dispatcher: a newly raised interrupt is taken
        // before the slice's first instruction.
        if (z->cyc < until && (z->nmi_pending || (z->int_pending && z->iff1))) z80_take_interrupts(z);
        while (z->cyc < until) z80_step(z);
    }
}

int sms_run_frame(sms *s, uint32_t *pixels, int16_t *audio) {
    s->sample_count = 0;
    if ((s->inputs & SMS_PAUSE) && !(s->prev_inputs & SMS_PAUSE)) s->cpu.nmi_pending = 1;
    s->prev_inputs = s->inputs;
    s->frame_start = s->frames * (unsigned long)(LINES * CYCLES_PER_LINE);
    for (int line = 0; line < LINES; line++) {
        s->line = line;
        unsigned long line_start = s->frame_start + (unsigned long)line * CYCLES_PER_LINE;
        if (line == 0) s->vscroll_latch = s->reg[9];
        if (line < ACTIVE_LINES) render_line(s, line);
        if (line <= ACTIVE_LINES) {
            if (s->line_counter == 0) {
                s->line_counter = s->reg[10];
                s->line_flag = 1;
            } else {
                s->line_counter--;
            }
        } else {
            s->line_counter = s->reg[10];
        }
        if (line == ACTIVE_LINES) s->status |= 0x80;
        if (irq_level(s)) s->cpu.int_pending = 1;
        run_cpu(s, line_start + CYCLES_PER_LINE);
#ifdef SMS_LINE_HOOK
        SMS_LINE_HOOK(s, line);
#endif
    }
    psg_catch_up(s);
    s->frames++;
    memcpy(pixels, s->frame, sizeof(uint32_t) * SMS_W * SMS_H);
    memcpy(audio, s->samples, sizeof(int16_t) * (size_t)s->sample_count);
    return s->sample_count;
}

int sms_take_missed(sms *s, uint32_t *out, int max) {
    int c = 0;
    uint32_t keys = (uint32_t)(s->banks + 1) << 16;
    for (uint32_t k = 0; k < keys && c < max; k++)
        if (s->missed[k >> 3] & (1 << (k & 7))) out[c++] = k;
    return c;
}

uint8_t sms_peek(sms *s, uint32_t a) { return a >= 0xC000 && a <= 0xFFFF ? s->ram[a & 0x1FFF] : 0; }
