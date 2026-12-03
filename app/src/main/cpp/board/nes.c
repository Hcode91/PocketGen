// NES console. See nes.h.
#define _POSIX_C_SOURCE 200809L
#include "nes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/m6502recomp.h"

#define CPU_HZ 1789773.0
#define DOTS_PER_LINE 341
#define LINES 262

typedef void (*m6502_run_fn)(m6502 *z, unsigned long until);

// 2C02 palette (sRGB).
static const uint32_t nes_rgb[64] = {
    0x666666, 0x002A88, 0x1412A7, 0x3B00A4, 0x5C007E, 0x6E0040, 0x6C0600, 0x561D00,
    0x333500, 0x0B4800, 0x005200, 0x004F08, 0x00404D, 0x000000, 0x000000, 0x000000,
    0xADADAD, 0x155FD9, 0x4240FF, 0x7527FE, 0xA01ACC, 0xB71E7B, 0xB53120, 0x994E00,
    0x6B6D00, 0x388700, 0x0C9300, 0x008F32, 0x007C8D, 0x000000, 0x000000, 0x000000,
    0xFFFEFF, 0x64B0FF, 0x9290FF, 0xC676FF, 0xF36AFF, 0xFE6ECC, 0xFE8170, 0xEA9E22,
    0xBCBE00, 0x88D800, 0x5CE430, 0x45E082, 0x48CDDE, 0x4F4F4F, 0x000000, 0x000000,
    0xFFFEFF, 0xC0DFFF, 0xD3D2FF, 0xE8C8FF, 0xFBC2FF, 0xFEC4EA, 0xFECCC5, 0xF7D8A5,
    0xE4E594, 0xCFEF96, 0xBDF4AB, 0xB3F3CC, 0xB5EBF2, 0xB8B8B8, 0x000000, 0x000000,
};

// ---------------------------------------------------------------------------
// PPU memory

static uint16_t nt_index(nes *n, uint16_t addr) {
    addr &= 0x0FFF;
    return n->vertical_mirroring ? (uint16_t)(addr & 0x07FF) : (uint16_t)(((addr >> 1) & 0x400) | (addr & 0x3FF));
}

static uint8_t *palette_slot(nes *n, uint16_t addr) {
    uint16_t i = addr & 0x1F;
    if ((i & 0x13) == 0x10) i &= 0x0F;  // 3F10/14/18/1C mirror 3F00/04/08/0C
    return &n->palette[i];
}

static uint8_t ppu_read(nes *n, uint16_t addr) {
    addr &= 0x3FFF;
    if (addr < 0x2000) return n->chr[addr & 0x1FFF];
    if (addr < 0x3F00) return n->vram[nt_index(n, addr)];
    return *palette_slot(n, addr);
}

static void ppu_write(nes *n, uint16_t addr, uint8_t v) {
    addr &= 0x3FFF;
    if (addr < 0x2000) { if (n->chr_ram) n->chr[addr] = v; }
    else if (addr < 0x3F00) n->vram[nt_index(n, addr)] = v;
    else *palette_slot(n, addr) = v & 0x3F;
}

// ---------------------------------------------------------------------------
// CPU bus

// Offset into PRG ROM for addr (8000-FFFF) with `bank` in the UxROM window.
static int prg_index(const nes *n, int bank, uint16_t a) {
    if (n->mapper == 2) {
        if (a < 0xC000) return bank * 0x4000 + (a - 0x8000);
        return (n->prg_banks - 1) * 0x4000 + (a - 0xC000);
    }
    return (a - 0x8000) & (n->prg_size - 1);
}

static void apu_catch_up(nes *n);

static uint8_t bus_read(void *u, uint16_t a) {
    nes *n = (nes *)u;
    if (a < 0x2000) return n->ram[a & 0x7FF];
    if (a < 0x4000) {
        switch (a & 7) {
        case 2: {
            uint8_t r = (uint8_t)((n->status & 0xE0) | (n->read_buffer & 0x1F));
            n->status &= 0x7F;
            n->w = 0;
            return r;
        }
        case 4: return n->oam[n->oam_addr];
        case 7: {
            uint16_t addr = n->v & 0x3FFF;
            uint8_t r;
            if (addr < 0x3F00) { r = n->read_buffer; n->read_buffer = ppu_read(n, addr); }
            else { r = ppu_read(n, addr); n->read_buffer = ppu_read(n, (uint16_t)(addr - 0x1000)); }
            n->v = (uint16_t)((n->v + ((n->ctrl & 4) ? 32 : 1)) & 0x7FFF);
            return r;
        }
        default: return 0;
        }
    }
    if (a == 0x4015) { apu_catch_up(n); return pg_apu_status(&n->apu); }
    if (a == 0x4016) {
        if (n->strobe) return (uint8_t)(0x40 | (n->pad & 1));
        uint8_t r = (uint8_t)(0x40 | (n->pad_shift & 1));
        n->pad_shift = (uint8_t)((n->pad_shift >> 1) | 0x80);
        return r;
    }
    if (a == 0x4017) return 0x40;
    if (a < 0x6000) return 0;
    if (a < 0x8000) return n->prg_ram[a - 0x6000];
    return n->prg[prg_index(n, n->prg_bank, a)];
}

static void bus_write(void *u, uint16_t a, uint8_t v) {
    nes *n = (nes *)u;
    if (a < 0x2000) { n->ram[a & 0x7FF] = v; return; }
    if (a < 0x4000) {
        switch (a & 7) {
        case 0: {
            uint8_t old = n->ctrl;
            n->ctrl = v;
            n->t = (uint16_t)((n->t & 0xF3FF) | ((v & 3) << 10));
            // enabling NMI during vblank fires it straight away
            if (!(old & 0x80) && (v & 0x80) && (n->status & 0x80)) n->cpu.nmi_pending = 1;
        } break;
        case 1: n->mask = v; break;
        case 3: n->oam_addr = v; break;
        case 4: n->oam[n->oam_addr++] = v; break;
        case 5:
            if (!n->w) { n->fine_x = v & 7; n->t = (uint16_t)((n->t & 0xFFE0) | (v >> 3)); n->w = 1; }
            else { n->t = (uint16_t)((n->t & 0x8C1F) | ((v & 7) << 12) | ((v & 0xF8) << 2)); n->w = 0; }
            break;
        case 6:
            if (!n->w) { n->t = (uint16_t)((n->t & 0x00FF) | ((v & 0x3F) << 8)); n->w = 1; }
            else { n->t = (uint16_t)((n->t & 0xFF00) | v); n->v = n->t; n->w = 0; }
            break;
        case 7:
            ppu_write(n, n->v, v);
            n->v = (uint16_t)((n->v + ((n->ctrl & 4) ? 32 : 1)) & 0x7FFF);
            break;
        }
        return;
    }
    if (a == 0x4014) {
        uint16_t page = (uint16_t)(v << 8);
        for (int i = 0; i < 256; i++) n->oam[(n->oam_addr + i) & 0xFF] = bus_read(n, (uint16_t)(page + i));
        n->cpu.cyc += 513 + (n->cpu.cyc & 1);
        return;
    }
    if (a == 0x4016) {
        n->strobe = v & 1;
        if (n->strobe) n->pad_shift = n->pad;
        return;
    }
    if (a <= 0x4017) { apu_catch_up(n); pg_apu_write(&n->apu, a, v); return; }
    if (a >= 0x6000 && a < 0x8000) { n->prg_ram[a - 0x6000] = v; return; }
    if (a >= 0x8000 && n->mapper == 2) {
        // UNROM has bus conflicts: the ROM drives the bus too, so the bank
        // number is the written value ANDed with the ROM byte at that address.
        uint8_t rom = n->prg[prg_index(n, n->prg_bank, a)];
        n->prg_bank = (v & rom) % n->prg_banks;
    }
}

static uint8_t dmc_read(void *u, uint16_t a) { return bus_read(u, a); }

// The APU runs lazily: it catches up to the CPU before every register access
// and at the end of each frame.
static void apu_catch_up(nes *n) {
    unsigned long now = n->cpu.cyc;
    if (now > n->apu_cycles) {
        pg_apu_run(&n->apu, (int)(now - n->apu_cycles));
        n->apu_cycles = now;
    }
}

// ---------------------------------------------------------------------------
// Rendering

static void render_line(nes *n, int line) {
    uint8_t *px = n->line_pixels;
    int show_bg = n->mask & 0x08, show_sp = n->mask & 0x10;
    uint8_t bg_opaque[256];
    memset(bg_opaque, 0, sizeof bg_opaque);

    if (show_bg) {
        uint16_t vv = n->v;
        int fine_y = (vv >> 12) & 7;
        uint16_t base = (n->ctrl & 0x10) ? 0x1000 : 0;
        uint8_t tile_px[33 * 8], tile_pal[33];
        for (int i = 0; i < 33; i++) {
            uint8_t tile = ppu_read(n, (uint16_t)(0x2000 | (vv & 0x0FFF)));
            uint8_t attr = ppu_read(n, (uint16_t)(0x23C0 | (vv & 0x0C00) | ((vv >> 4) & 0x38) | ((vv >> 2) & 0x07)));
            int shift = ((vv >> 4) & 4) | (vv & 2);
            tile_pal[i] = (attr >> shift) & 3;
            uint8_t lo = ppu_read(n, (uint16_t)(base + tile * 16 + fine_y));
            uint8_t hi = ppu_read(n, (uint16_t)(base + tile * 16 + fine_y + 8));
            for (int b = 0; b < 8; b++) tile_px[i * 8 + b] = (uint8_t)(((lo >> (7 - b)) & 1) | (((hi >> (7 - b)) & 1) << 1));
            // coarse x increment, switching horizontal nametable at the edge
            if ((vv & 0x001F) == 31) { vv &= (uint16_t)~0x001F; vv ^= 0x0400; }
            else vv++;
        }
        for (int x = 0; x < 256; x++) {
            int pos = x + n->fine_x;
            uint8_t p = tile_px[pos];
            if (x < 8 && !(n->mask & 0x02)) p = 0;
            bg_opaque[x] = p != 0;
            px[x] = p ? (uint8_t)(tile_pal[pos >> 3] * 4 + p) : 0;
        }
    } else {
        memset(px, 0, 256);
    }

    if (show_sp) {
        int h = (n->ctrl & 0x20) ? 16 : 8;
        int found = 0;
        int idx[8];
        for (int i = 0; i < 64 && found < 9; i++) {
            int row = line - (n->oam[i * 4] + 1);
            if (row < 0 || row >= h) continue;
            if (found == 8) { n->status |= 0x20; break; }
            idx[found++] = i;
        }
        uint8_t done[256];
        memset(done, 0, sizeof done);
        for (int k = 0; k < found; k++) {
            int i = idx[k];
            const uint8_t *s = &n->oam[i * 4];
            int row = line - (s[0] + 1);
            uint8_t tile = s[1], attr = s[2];
            if (attr & 0x80) row = h - 1 - row;
            uint16_t addr;
            if (h == 16) {
                addr = (uint16_t)(((tile & 1) ? 0x1000 : 0) + ((tile & 0xFE) + (row >> 3)) * 16 + (row & 7));
            } else {
                addr = (uint16_t)(((n->ctrl & 0x08) ? 0x1000 : 0) + tile * 16 + row);
            }
            uint8_t lo = ppu_read(n, addr), hi = ppu_read(n, (uint16_t)(addr + 8));
            for (int b = 0; b < 8; b++) {
                int x = s[3] + b;
                if (x > 255) break;
                int bit = (attr & 0x40) ? b : 7 - b;
                uint8_t p = (uint8_t)(((lo >> bit) & 1) | (((hi >> bit) & 1) << 1));
                if (!p) continue;
                if (x < 8 && !(n->mask & 0x04)) continue;
                if (i == 0 && bg_opaque[x] && x != 255 && show_bg) n->status |= 0x40;
                if (done[x]) continue;  // an earlier sprite already owns this pixel
                done[x] = 1;
                if ((attr & 0x20) && bg_opaque[x]) continue;  // behind the background
                px[x] = (uint8_t)(0x10 + (attr & 3) * 4 + p);
            }
        }
    }

    uint32_t *out = n->frame + line * NES_W;
    uint8_t gray = (n->mask & 1) ? 0x30 : 0x3F;
    for (int x = 0; x < 256; x++) {
        uint8_t c = n->palette[px[x] ? px[x] : 0] & gray;
        out[x] = 0xFF000000u | nes_rgb[c];
    }
}

static void blank_line(nes *n, int line) {
    uint32_t c = 0xFF000000u | nes_rgb[n->palette[0] & 0x3F];
    uint32_t *out = n->frame + line * NES_W;
    for (int x = 0; x < 256; x++) out[x] = c;
}

static void increment_y(nes *n) {
    uint16_t v = n->v;
    if ((v & 0x7000) != 0x7000) v += 0x1000;
    else {
        v &= (uint16_t)~0x7000;
        int y = (v & 0x03E0) >> 5;
        if (y == 29) { y = 0; v ^= 0x0800; }
        else if (y == 31) y = 0;
        else y++;
        v = (uint16_t)((v & ~0x03E0) | (y << 5));
    }
    n->v = v;
}

// ---------------------------------------------------------------------------
// Recompiled-code hooks

static uint32_t key_for(const nes *n, uint16_t pc) {
    if (n->mapper == 2 && pc < 0xC000) return PG_KEY(n->prg_bank + 1, pc);
    return pc;
}

static void hook_fallback(m6502 *z) {
    nes *n = (nes *)z->userdata;
    if (!z->jammed) {
        n->interp_steps++;
        if (z->pc >= 0x8000) {
            uint32_t k = key_for(n, z->pc);
            n->missed[k >> 3] |= (uint8_t)(1 << (k & 7));
        }
    }
    m6502_step(z);
}
static int hook_bank(m6502 *z) { return ((nes *)z->userdata)->prg_bank; }
static void hook_irq(m6502 *z) { m6502_take_interrupts(z); }

static int fetch_code(void *user, int bank, uint16_t a) {
    nes *n = (nes *)user;
    if (a < 0x8000) return -1;
    return n->prg[prg_index(n, bank, a)];
}

// ---------------------------------------------------------------------------

nes *nes_create(const uint8_t *img, int size, const char **error) {
    *error = NULL;
    if (size < 16 || memcmp(img, "NES\x1a", 4) != 0) { *error = "Not an NES ROM (.nes) file"; return NULL; }
    int clean_tail = !img[12] && !img[13] && !img[14] && !img[15];
    int nes2 = (img[7] & 0x0C) == 0x08;
    int mapper = (img[6] >> 4) | ((nes2 || clean_tail) ? (img[7] & 0xF0) : 0);
    int prg_banks = img[4], chr_banks = img[5];
    int trainer = (img[6] & 4) ? 512 : 0;
    if (mapper != 0 && mapper != 2) { *error = "This cartridge type is not supported yet (NROM and UxROM only)"; return NULL; }
    if (mapper == 0 && prg_banks != 1 && prg_banks != 2) { *error = "Unexpected PRG size for an NROM cartridge"; return NULL; }
    if (mapper == 2 && (prg_banks < 2 || prg_banks > 16)) { *error = "Unexpected PRG size for a UxROM cartridge"; return NULL; }
    if (chr_banks > 1) { *error = "Unexpected CHR size for this cartridge"; return NULL; }
    int need = 16 + trainer + prg_banks * 0x4000 + chr_banks * 0x2000;
    if (size < need) { *error = "The ROM file is shorter than its header says"; return NULL; }

    nes *n = (nes *)calloc(1, sizeof *n);
    if (!n) { *error = "Out of memory"; return NULL; }
    n->mapper = mapper;
    n->prg_banks = prg_banks;
    n->prg_size = prg_banks * 0x4000;
    n->prg = (uint8_t *)malloc((size_t)n->prg_size);
    n->missed = (uint8_t *)calloc((size_t)(prg_banks + 1) * 65536 / 8, 1);
    if (!n->prg || !n->missed) { nes_destroy(n); *error = "Out of memory"; return NULL; }
    memcpy(n->prg, img + 16 + trainer, (size_t)n->prg_size);
    if (chr_banks) memcpy(n->chr, img + 16 + trainer + n->prg_size, 0x2000);
    else n->chr_ram = 1;
    n->vertical_mirroring = img[6] & 1;
    return n;
}

void nes_destroy(nes *n) {
    if (!n) return;
    pg_native_free(&n->native);
    free(n->prg);
    free(n->missed);
    free(n);
}

void nes_reset(nes *n) {
    memset(n->ram, 0, sizeof n->ram);
    memset(n->vram, 0, sizeof n->vram);
    memset(n->oam, 0, sizeof n->oam);
    memset(n->palette, 0, sizeof n->palette);
    n->prg_bank = 0;
    n->ctrl = n->mask = n->status = n->oam_addr = 0;
    n->v = n->t = 0;
    n->fine_x = n->w = n->read_buffer = 0;
    n->apu.read = dmc_read;
    n->apu.user = n;
    n->apu.out = n->samples;
    n->apu.out_cap = NES_MAX_SAMPLES;
    pg_apu_init(&n->apu, CPU_HZ, NES_AUDIO_RATE);
    n->apu.read = dmc_read;
    n->apu.user = n;
    memset(&n->cpu, 0, sizeof n->cpu);
    n->cpu.read_byte = bus_read;
    n->cpu.write_byte = bus_write;
    n->cpu.userdata = n;
    m6502_init(&n->cpu);
    n->apu_cycles = n->cpu.cyc;
    n->frame_start = 0;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int nes_recompile(nes *n, const uint32_t *extra, int extra_count) {
    pg_native_free(&n->native);
    n->native_ok = 0;
    int count = 3 + (extra_count > 0 ? extra_count : 0);
    uint32_t *entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)count);
    if (!entries) { snprintf(n->status_text, sizeof n->status_text, "Out of memory"); return 0; }
    entries[0] = (uint32_t)(bus_read(n, 0xFFFC) | (bus_read(n, 0xFFFD) << 8));  // reset
    entries[1] = (uint32_t)(bus_read(n, 0xFFFA) | (bus_read(n, 0xFFFB) << 8));  // NMI
    entries[2] = (uint32_t)(bus_read(n, 0xFFFE) | (bus_read(n, 0xFFFF) << 8));  // IRQ/BRK
    for (int i = 0; i < extra_count; i++) entries[3 + i] = extra[i];

    pg_m6502_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.fetch = fetch_code;
    cfg.user = n;
    cfg.entries = entries;
    cfg.entry_count = count;
    // Stop on the exact instruction where a scanline's budget runs out, as the
    // interpreter does; raster effects depend on it.
    cfg.check_every_instruction = 1;
    pg_window win = {0x8000, 0xBFFF, n->prg_banks};
    if (n->mapper == 2) {
        cfg.window = &win;
        cfg.bank_write_threshold = 0x8000;
    }
    double t0 = now_ms();
    pg_recomp_result res;
    int rc = pg_m6502_recompile(&cfg, &res);
    free(entries);
    if (rc) { snprintf(n->status_text, sizeof n->status_text, "Recompiler failed; using the interpreter"); return 0; }
    double t1 = now_ms();
    pg_native_hooks hooks = {(void *)hook_fallback, (void *)hook_bank, (void *)hook_irq};
    rc = pg_native_build(&n->native, pg_m6502rt_text, pg_m6502_prelude, res.source, &hooks);
    double t2 = now_ms();
    n->translated = res.instructions;
    free(res.source);
    if (rc) {
        snprintf(n->status_text, sizeof n->status_text, "Native build failed, using the interpreter: %s", n->native.error);
        return 0;
    }
    n->native_ok = 1;
    snprintf(n->status_text, sizeof n->status_text, "Recompiled %d instructions (%.0f ms) and compiled them (%.0f ms)",
             res.instructions, t1 - t0, t2 - t1);
    return 1;
}

void nes_set_pad(nes *n, uint8_t bits) {
    // a real pad can't press opposite directions together
    if ((bits & (NES_LEFT | NES_RIGHT)) == (NES_LEFT | NES_RIGHT)) bits &= (uint8_t)~(NES_LEFT | NES_RIGHT);
    if ((bits & (NES_UP | NES_DOWN)) == (NES_UP | NES_DOWN)) bits &= (uint8_t)~(NES_UP | NES_DOWN);
    n->pad = bits;
}

static void run_cpu(nes *n, unsigned long until) {
    m6502 *z = &n->cpu;
    if (n->native_ok) ((m6502_run_fn)n->native.run)(z, until);
    else while (z->cyc < until) m6502_step(z);
}

int nes_run_frame(nes *n, uint32_t *pixels, int16_t *audio) {
    unsigned long dot0 = n->frames * (unsigned long)(DOTS_PER_LINE * LINES);
    n->apu.out_count = 0;
    for (int line = 0; line < LINES; line++) {
        unsigned long line_dot = dot0 + (unsigned long)line * DOTS_PER_LINE;
        if (line == 241) {
            n->status |= 0x80;
            // The instruction in progress when vblank starts still completes
            // before the NMI is taken, and can read the new flag. Games that
            // poll $2002 with NMI on (Pro Wrestling) depend on that window.
            run_cpu(n, n->cpu.cyc + 1);
            if (n->ctrl & 0x80) n->cpu.nmi_pending = 1;
        }
        if (line == 261) n->status &= 0x1F;
        int rendering = (n->mask & 0x18) != 0;
        run_cpu(n, (line_dot + 256) / 3);
        if (line < 240) {
            if (rendering) render_line(n, line);
            else blank_line(n, line);
        }
        if (rendering && (line < 240 || line == 261)) {
            increment_y(n);
            n->v = (uint16_t)((n->v & ~0x041F) | (n->t & 0x041F));
            if (line == 261) n->v = (uint16_t)((n->v & ~0x7BE0) | (n->t & 0x7BE0));
        }
        run_cpu(n, (line_dot + DOTS_PER_LINE) / 3);
    }
    apu_catch_up(n);
    n->frames++;
    memcpy(pixels, n->frame + 8 * NES_W, sizeof(uint32_t) * NES_W * NES_H);
    int count = n->apu.out_count;
    memcpy(audio, n->samples, sizeof(int16_t) * (size_t)count);
    return count;
}

int nes_take_missed(nes *n, uint32_t *out, int max) {
    int c = 0;
    uint32_t keys = (uint32_t)(n->mapper == 2 ? n->prg_banks + 1 : 1) << 16;
    for (uint32_t k = 0; k < keys && c < max; k++)
        if (n->missed[k >> 3] & (1 << (k & 7))) out[c++] = k;
    return c;
}
