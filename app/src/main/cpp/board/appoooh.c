// Appoooh board. See appoooh.h.
#define _POSIX_C_SOURCE 200809L
#include "appoooh.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/z80recomp.h"

#define CPU_HZ 3072000
#define CYCLES_PER_FRAME (CPU_HZ / 60)                                       // 51200
#define CYCLES_PER_SAMPLE (CYCLES_PER_FRAME / APPOOOH_SAMPLES_PER_FRAME)      // 64
#define SN_TICKS_PER_SAMPLE (CYCLES_PER_SAMPLE / 16)                         // 4
#define MSM_SAMPLE_EVERY 8                                                   // 6 kHz

#define WINDOW_LO 0xA000
#define WINDOW_HI 0xDFFF

// ---------------------------------------------------------------------------
// Memory and I/O

static uint8_t mem_read(void *u, uint16_t addr) {
    appoooh *a = (appoooh *)u;
    if (addr < WINDOW_LO) return a->cpu[addr];
    if (addr <= WINDOW_HI) return a->bank ? a->cpu[0x10000 + (addr - WINDOW_LO)] : a->cpu[addr];
    return a->ram[addr - 0xE000];
}

static void mem_write(void *u, uint16_t addr, uint8_t v) {
    appoooh *a = (appoooh *)u;
    if (addr >= 0xE000) a->ram[addr - 0xE000] = v;
}

static uint8_t port_in(z80 *z, uint8_t port) {
    appoooh *a = (appoooh *)z->userdata;
    uint32_t in = a->inputs;
    switch (port) {
    case 0x00:
        return (uint8_t)(((in & APP_UP) ? 0x01 : 0) | ((in & APP_RIGHT) ? 0x02 : 0) |
                         ((in & APP_DOWN) ? 0x04 : 0) | ((in & APP_LEFT) ? 0x08 : 0) |
                         ((in & APP_B1) ? 0x10 : 0) | ((in & APP_COIN) ? 0x20 : 0) |
                         ((in & APP_SERVICE) ? 0x40 : 0) | ((in & APP_B2) ? 0x80 : 0));
    case 0x01:
        return (uint8_t)(((in & APP_START1) ? 0x20 : 0) | ((in & APP_START2) ? 0x40 : 0));
    case 0x03:
        return a->dsw;
    case 0x04:
        return (uint8_t)((in & APP_B3) ? 0x01 : 0);
    default:
        return 0;
    }
}

static void add_event(appoooh *a, uint8_t kind, uint8_t data) {
    if (a->event_count >= (int)(sizeof a->events / sizeof a->events[0])) return;
    unsigned long c = a->cpu_state.cyc > a->frame_start ? a->cpu_state.cyc - a->frame_start : 0;
    appoooh_event *e = &a->events[a->event_count++];
    e->cyc = (uint32_t)(c > CYCLES_PER_FRAME ? CYCLES_PER_FRAME : c);
    e->kind = kind;
    e->data = data;
}

static void port_out(z80 *z, uint8_t port, uint8_t v) {
    appoooh *a = (appoooh *)z->userdata;
    switch (port) {
    case 0x00: case 0x01: case 0x02: add_event(a, port, v); break;
    case 0x03: add_event(a, 3, v); break;
    case 0x04:
        a->nmi_mask = v & 1;
        a->flip = (v >> 1) & 1;
        a->priority = (v >> 4) & 3;
        a->bank = (v >> 6) & 1;
        break;
    case 0x05: a->scroll_x = v; break;
    }
}

// ---------------------------------------------------------------------------
// Hooks for the recompiled code

static void hook_fallback(z80 *z) {
    appoooh *a = (appoooh *)z->userdata;
    if (!z->halted) {
        a->interp_steps++;
        uint16_t pc = z->pc;
        if (pc < 0xE000) {
            uint32_t key = (pc >= WINDOW_LO && pc <= WINDOW_HI) ? PG_KEY(a->bank + 1, pc) : PG_KEY(0, pc);
            if (!(a->missed[key >> 3] & (1 << (key & 7)))) {
                a->missed[key >> 3] |= (uint8_t)(1 << (key & 7));
                a->missed_new++;
            }
        }
    }
    z80_step(z);
}

static int hook_bank(z80 *z) { return ((appoooh *)z->userdata)->bank; }
static void hook_irq(z80 *z) { z80_take_interrupts(z); }

static int fetch_code(void *user, int bank, uint16_t addr) {
    appoooh *a = (appoooh *)user;
    if (addr < WINDOW_LO) return a->cpu[addr];
    if (addr <= WINDOW_HI) return bank ? a->cpu[0x10000 + (addr - WINDOW_LO)] : a->cpu[addr];
    return -1;
}

// ---------------------------------------------------------------------------
// Graphics decode (layouts from the MAME driver)

static int bit_at(const uint8_t *base, int bitoff) {
    // MAME numbers bits from the MSB of each byte.
    return (base[bitoff >> 3] >> (7 - (bitoff & 7))) & 1;
}

static void decode_gfx(appoooh *a) {
    for (int g = 0; g < 2; g++) {
        const uint8_t *src = g ? a->gfx2 : a->gfx1;
        const int frac = 0x4000 * 8;  // RGN_FRAC(1,3) in bits
        const int planes[3] = {2 * frac, frac, 0};
        for (int code = 0; code < 2048; code++) {
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++) {
                    int off = code * 64 + y * 8 + (7 - x);
                    int p = 0;
                    for (int pl = 0; pl < 3; pl++) p = (p << 1) | bit_at(src, planes[pl] + off);
                    a->chars[g][code * 64 + y * 8 + x] = (uint8_t)p;
                }
        }
        for (int code = 0; code < 512; code++) {
            for (int y = 0; y < 16; y++)
                for (int x = 0; x < 16; x++) {
                    int xo = x < 8 ? (7 - x) : (64 + 7 - (x - 8));
                    int yo = y < 8 ? y * 8 : (16 + (y - 8)) * 8;
                    int off = code * 256 + yo + xo;
                    int p = 0;
                    for (int pl = 0; pl < 3; pl++) p = (p << 1) | bit_at(src, planes[pl] + off);
                    a->sprites[g][code * 256 + y * 16 + x] = (uint8_t)p;
                }
        }
    }
    for (int i = 0; i < 512; i++) {
        uint8_t pen = (uint8_t)((a->proms[0x20 + i] & 0x0f) | (i < 0x100 ? 0x00 : 0x10));
        uint8_t c = a->proms[pen];
        int r = 0x21 * ((c >> 0) & 1) + 0x47 * ((c >> 1) & 1) + 0x97 * ((c >> 2) & 1);
        int gr = 0x21 * ((c >> 3) & 1) + 0x47 * ((c >> 4) & 1) + 0x97 * ((c >> 5) & 1);
        int b = 0x52 * ((c >> 6) & 1) + 0xad * ((c >> 7) & 1);
        a->palette[i] = 0xFF000000u | (uint32_t)(r << 16) | (uint32_t)(gr << 8) | (uint32_t)b;
    }
}

// ---------------------------------------------------------------------------
// Video

static uint16_t frame_pens[256 * 256];

static void draw_tilemap(appoooh *a, int layer, int transparent) {
    const uint8_t *video = a->ram + (layer ? 0x1820 : 0x1020);
    const uint8_t *color = a->ram + (layer ? 0x1C20 : 0x1420);
    const uint8_t *gfx = a->chars[layer];
    const int base = layer ? 256 : 0;
    for (int y = 0; y < 256; y++) {
        int ty = (y + 8) & 255;  // scrolldy 8
        int row = ty >> 3, py = ty & 7;
        for (int x = 0; x < 256; x++) {
            int idx = row * 32 + (x >> 3);
            uint8_t attr = color[idx];
            int code = video[idx] + 256 * ((attr >> 5) & 7);  // 0..2047
            int px = x & 7;
            if (attr & 0x10) px = 7 - px;
            uint8_t pix = gfx[code * 64 + py * 8 + px];
            if (transparent && pix == 0) continue;
            frame_pens[y * 256 + x] = (uint16_t)(base + (attr & 0x0f) * 8 + pix);
        }
    }
}

static void draw_sprites(appoooh *a, int set) {
    const uint8_t *spr = a->ram + (set ? 0x1800 : 0x1000);
    const uint8_t *gfx = a->sprites[set];
    const int base = set ? 256 : 0;
    int flipy = a->flip;
    for (int offs = 0x20 - 4; offs >= 0; offs -= 4) {
        int sy = 240 - spr[offs + 0];
        int code = ((spr[offs + 1] >> 2) + ((spr[offs + 2] >> 5) & 0x07) * 0x40) & 511;
        int color = spr[offs + 2] & 0x0f;
        int sx = spr[offs + 3];
        int flipx = spr[offs + 1] & 0x01;
        if (sx >= 248) sx -= 256;
        if (flipy) { sx = 239 - sx; sy = 239 - sy; flipx = !flipx; }
        for (int y = 0; y < 16; y++) {
            int dy = sy + y;
            if (dy < 0 || dy > 255) continue;
            int gy = flipy ? 15 - y : y;
            for (int x = 0; x < 16; x++) {
                int dx = sx + x;
                if (dx < 0 || dx > 255) continue;
                int gx = flipx ? 15 - x : x;
                uint8_t pix = gfx[code * 256 + gy * 16 + gx];
                if (pix) frame_pens[dy * 256 + dx] = (uint16_t)(base + color * 8 + pix);
            }
        }
    }
}

static void render(appoooh *a, uint32_t *pixels) {
    draw_tilemap(a, 1, 0);
    if (a->priority == 0) draw_tilemap(a, 0, 1);
    if (a->priority == 1) { draw_sprites(a, 0); draw_sprites(a, 1); }
    else { draw_sprites(a, 1); draw_sprites(a, 0); }
    if (a->priority != 0) draw_tilemap(a, 0, 1);

    // Visible area: rows 16..239. Flip-screen (cocktail) shows the image upside down.
    for (int y = 0; y < APPOOOH_H; y++) {
        int sy = a->flip ? (255 - (16 + y)) : 16 + y;
        const uint16_t *row = frame_pens + sy * 256;
        uint32_t *out = pixels + y * APPOOOH_W;
        if (a->flip) for (int x = 0; x < 256; x++) out[x] = a->palette[row[255 - x]];
        else for (int x = 0; x < 256; x++) out[x] = a->palette[row[x]];
    }
}

// ---------------------------------------------------------------------------
// Audio

static void adpcm_clock(appoooh *a) {
    if (a->adpcm_playing) {
        uint8_t data = a->adpcm[(a->adpcm_address / 2) & 0xFFFF];
        if (data == 0x70) {
            a->msm.reset = 1;
            a->adpcm_playing = 0;
        } else {
            a->msm.data = (a->adpcm_address & 1) ? (data & 0xf) : (data >> 4);
            a->adpcm_address = (a->adpcm_address + 1) & 0x1ffff;
        }
    }
    pg_msm5205_update(&a->msm);
}

static void render_audio(appoooh *a, int16_t *audio) {
    int ev = 0;
    for (int i = 0; i < APPOOOH_SAMPLES_PER_FRAME; i++) {
        uint32_t now = (uint32_t)(i * CYCLES_PER_SAMPLE);
        while (ev < a->event_count && a->events[ev].cyc <= now) {
            appoooh_event *e = &a->events[ev++];
            if (e->kind < 3) pg_sn76489_write(&a->sn[e->kind], e->data);
            else {
                a->adpcm_address = (uint32_t)(e->data << 8) * 2;
                a->msm.reset = 0;
                a->adpcm_playing = 1;
            }
        }
        int32_t sn = 0;
        for (int t = 0; t < SN_TICKS_PER_SAMPLE; t++)
            for (int c = 0; c < 3; c++) sn += pg_sn76489_tick(&a->sn[c]);
        if (++a->msm_phase >= MSM_SAMPLE_EVERY) { a->msm_phase = 0; adpcm_clock(a); }

        float mix = (float)sn / (32768.0f * SN_TICKS_PER_SAMPLE) * 0.30f + pg_msm5205_output(&a->msm) * 0.50f;
        // remove DC (the PSGs are unipolar)
        float out = mix - a->dc_prev_in + 0.995f * a->dc_prev_out;
        a->dc_prev_in = mix;
        a->dc_prev_out = out;
        int v = (int)(out * 0.8f * 32767.0f);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        audio[i] = (int16_t)v;
    }
    // Events past the end of the frame carry into the next one.
    int left = a->event_count - ev;
    for (int k = 0; k < left; k++) {
        a->events[k] = a->events[ev + k];
        a->events[k].cyc = 0;
    }
    a->event_count = left;
}

// ---------------------------------------------------------------------------

appoooh *appoooh_create(void) {
    appoooh *a = (appoooh *)calloc(1, sizeof *a);
    if (!a) return NULL;
    a->missed = (uint8_t *)calloc(3 * 65536 / 8, 1);
    if (!a->missed) { free(a); return NULL; }
    // DIP switches: 1 coin 1 credit, demo sounds on, upright, easy.
    a->dsw = 0x60;
    return a;
}

void appoooh_destroy(appoooh *a) {
    if (!a) return;
    pg_z80_native_free(&a->native);
    free(a->missed);
    free(a);
}

void appoooh_reset(appoooh *a) {
    decode_gfx(a);
    memset(a->ram, 0, sizeof a->ram);
    z80 *z = &a->cpu_state;
    z80_init(z);
    z->read_byte = mem_read;
    z->write_byte = mem_write;
    z->port_in = port_in;
    z->port_out = port_out;
    z->userdata = a;
    a->bank = a->nmi_mask = a->flip = a->priority = a->scroll_x = 0;
    for (int i = 0; i < 3; i++) pg_sn76489_init(&a->sn[i]);
    pg_msm5205_init(&a->msm);
    a->adpcm_playing = 0;
    a->event_count = 0;
    a->frame_start = a->frame_end = 0;
    a->dc_prev_in = a->dc_prev_out = 0;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int appoooh_recompile(appoooh *a, const uint32_t *extra, int extra_count, int check_each_insn) {
    pg_z80_native_free(&a->native);
    a->native_ok = 0;

    int n = 3 + (extra_count > 0 ? extra_count : 0);
    uint32_t *entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)n);
    if (!entries) { snprintf(a->status, sizeof a->status, "Out of memory"); return 0; }
    entries[0] = 0x0000;  // reset
    entries[1] = 0x0038;  // IM 1
    entries[2] = 0x0066;  // NMI
    for (int i = 0; i < extra_count; i++) entries[3 + i] = extra[i];

    pg_window win = {WINDOW_LO, WINDOW_HI, 2};
    pg_recomp_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.fetch = fetch_code;
    cfg.user = a;
    cfg.window = &win;
    cfg.entries = entries;
    cfg.entry_count = n;
    cfg.check_every_instruction = check_each_insn;
    cfg.dispatch_after_out = 1;  // port 4 switches ROM banks

    double t0 = now_ms();
    pg_recomp_result res;
    int rc = pg_z80_recompile(&cfg, &res);
    free(entries);
    if (rc) { snprintf(a->status, sizeof a->status, "Recompiler failed; using the interpreter"); return 0; }
    double t1 = now_ms();

    pg_z80_hooks hooks = {hook_fallback, hook_bank, hook_irq};
    rc = pg_z80_native_build(&a->native, res.source, &hooks);
    double t2 = now_ms();
    a->translated = res.instructions;
    free(res.source);
    if (rc) {
        snprintf(a->status, sizeof a->status, "Native build failed, using the interpreter: %s", a->native.error);
        return 0;
    }
    a->native_ok = 1;
    snprintf(a->status, sizeof a->status, "Recompiled %d instructions (%.0f ms) and compiled them (%.0f ms)",
             res.instructions, t1 - t0, t2 - t1);
    return 1;
}

void appoooh_set_inputs(appoooh *a, uint32_t bits) { a->inputs = bits; }

void appoooh_run_frame(appoooh *a, uint32_t *pixels, int16_t *audio) {
    z80 *z = &a->cpu_state;
    // Frames sit on a fixed grid so small overshoots never accumulate.
    a->frame_start = a->frame_end;
    a->frame_end += CYCLES_PER_FRAME;
    unsigned long until = a->frame_end;
    if (a->nmi_mask) z80_gen_nmi(z);  // vblank
    if (a->native_ok) {
        ((pg_run_fn)a->native.run)(z, until);
    } else {
        // Same interrupt timing as the native path: take it before the first
        // instruction of the frame.
        if (z->nmi_pending || (z->int_pending && z->iff1)) z80_take_interrupts(z);
        while (z->cyc < until) z80_step(z);
    }
    render(a, pixels);
    render_audio(a, audio);
    a->frames++;
}

int appoooh_take_missed(appoooh *a, uint32_t *out, int max) {
    int n = 0;
    for (uint32_t k = 0; k < 3u * 65536u && n < max; k++) {
        if (a->missed[k >> 3] & (1 << (k & 7))) out[n++] = k;
    }
    a->missed_new = 0;
    return n;
}

uint8_t appoooh_peek(appoooh *s, uint32_t a) { return a >= 0xE000 && a <= 0xFFFF ? s->ram[a & 0x1FFF] : 0; }
