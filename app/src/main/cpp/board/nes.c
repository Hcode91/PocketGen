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
    switch (n->mirror) {
    case 0: return (uint16_t)(((addr >> 1) & 0x400) | (addr & 0x3FF));
    case 1: return (uint16_t)(addr & 0x07FF);
    case 2: return (uint16_t)(addr & 0x3FF);
    case 3: return (uint16_t)(0x400 | (addr & 0x3FF));
    default: return addr;
    }
}

static uint8_t *palette_slot(nes *n, uint16_t addr) {
    uint16_t i = addr & 0x1F;
    if ((i & 0x13) == 0x10) i &= 0x0F;  // 3F10/14/18/1C mirror 3F00/04/08/0C
    return &n->palette[i];
}

static uint8_t ppu_read(nes *n, uint16_t addr) {
    addr &= 0x3FFF;
    if (addr < 0x2000) return n->chr[n->chr_map[addr >> 10] + (addr & 0x3FF)];
    if (addr < 0x3F00) return n->vram[nt_index(n, addr)];
    return *palette_slot(n, addr);
}

static void ppu_write(nes *n, uint16_t addr, uint8_t v) {
    addr &= 0x3FFF;
    if (addr < 0x2000) { if (n->chr_ram) n->chr[n->chr_map[addr >> 10] + (addr & 0x3FF)] = v; }
    else if (addr < 0x3F00) n->vram[nt_index(n, addr)] = v;
    else *palette_slot(n, addr) = v & 0x3F;
}

// ---------------------------------------------------------------------------
// CPU bus

// Number of banks in the recompiler's window, by mapper.
static int window_banks(const nes *n) {
    switch (n->mapper) {
    case 2: return n->prg_banks;
    case 4: return n->prg_banks * 2;
    case 7: return n->prg_banks / 2;
    default: return 0;
    }
}

// Offset into PRG ROM for addr (8000-FFFF) with `bank` in the window that
// holds addr (16 KB UxROM bank, 8 KB MMC3 slot bank, 32 KB AxROM bank).
static int prg_index(const nes *n, int bank, uint16_t a) {
    switch (n->mapper) {
    case 2:
        if (a < 0xC000) return bank * 0x4000 + (a - 0x8000);
        return (n->prg_banks - 1) * 0x4000 + (a - 0xC000);
    case 4:
        if (a < 0xE000) return bank * 0x2000 + (a & 0x1FFF);
        return n->prg_size - 0x2000 + (a & 0x1FFF);
    case 7:
        return bank * 0x8000 + (a & 0x7FFF);
    default:
        return (a - 0x8000) & (n->prg_size - 1);
    }
}

// Bank in the window slot holding addr, as the recompiler numbers them.
static int current_bank(const nes *n, uint16_t a) {
    if (n->mapper == 4) return (int)(n->prg_map[(a - 0x8000) >> 13] / 0x2000);
    return n->prg_bank;
}

static void update_maps(nes *n) {
    switch (n->mapper) {
    case 2:
        n->prg_map[0] = (uint32_t)n->prg_bank * 0x4000; n->prg_map[1] = n->prg_map[0] + 0x2000;
        n->prg_map[2] = (uint32_t)n->prg_size - 0x4000; n->prg_map[3] = (uint32_t)n->prg_size - 0x2000;
        break;
    case 7:
        for (int i = 0; i < 4; i++) n->prg_map[i] = (uint32_t)n->prg_bank * 0x8000 + (uint32_t)i * 0x2000;
        break;
    case 4: {
        int banks8 = n->prg_banks * 2;
        uint32_t second_last = (uint32_t)(banks8 - 2) * 0x2000, last = (uint32_t)(banks8 - 1) * 0x2000;
        uint32_t r6 = (uint32_t)(n->mmc3_regs[6] % banks8) * 0x2000, r7 = (uint32_t)(n->mmc3_regs[7] % banks8) * 0x2000;
        if (n->mmc3_select & 0x40) { n->prg_map[0] = second_last; n->prg_map[2] = r6; }
        else { n->prg_map[0] = r6; n->prg_map[2] = second_last; }
        n->prg_map[1] = r7;
        n->prg_map[3] = last;
        if (!n->chr_ram || n->chr_size > 0x2000) {
            int banks1 = n->chr_size / 0x400;
            uint32_t m[8];
            m[0] = (uint32_t)((n->mmc3_regs[0] & 0xFE) % banks1) * 0x400; m[1] = m[0] + 0x400;
            m[2] = (uint32_t)((n->mmc3_regs[1] & 0xFE) % banks1) * 0x400; m[3] = m[2] + 0x400;
            for (int i = 0; i < 4; i++) m[4 + i] = (uint32_t)(n->mmc3_regs[2 + i] % banks1) * 0x400;
            for (int i = 0; i < 8; i++) n->chr_map[i] = (n->mmc3_select & 0x80) ? m[(i + 4) & 7] : m[i];
        }
        break;
    }
    default:
        for (int i = 0; i < 4; i++) n->prg_map[i] = (uint32_t)((i * 0x2000) % n->prg_size);
        break;
    }
}

static void mapper_write(nes *n, uint16_t a, uint8_t v) {
    switch (n->mapper) {
    case 2: {
        // UNROM has bus conflicts: the ROM drives the bus too, so the bank
        // number is the written value ANDed with the ROM byte at that address.
        uint8_t rom = n->prg[n->prg_map[(a - 0x8000) >> 13] + (a & 0x1FFF)];
        n->prg_bank = (v & rom) % n->prg_banks;
        break;
    }
    case 7:
        n->prg_bank = (v & 7) % (n->prg_banks / 2);
        n->mirror = (v & 0x10) ? 3 : 2;
        break;
    case 4:
        switch (a & 0xE001) {
        case 0x8000: n->mmc3_select = v; break;
        case 0x8001: n->mmc3_regs[n->mmc3_select & 7] = v; break;
        case 0xA000: if (n->mirror != 4) n->mirror = (v & 1) ? 0 : 1; break;
        case 0xC000: n->irq_latch = v; break;
        case 0xC001: n->irq_counter = 0; n->irq_reload = 1; break;
        case 0xE000: n->irq_enabled = 0; n->cpu.irq_line = 0; break;
        case 0xE001: n->irq_enabled = 1; break;
        }
        break;
    default: return;
    }
    update_maps(n);
}

// MMC3 counts scanlines through PPU address line A12 (once per rendered line).
static void mmc3_scanline(nes *n) {
    if (n->irq_counter == 0 || n->irq_reload) { n->irq_counter = n->irq_latch; n->irq_reload = 0; }
    else n->irq_counter--;
    if (n->irq_counter == 0 && n->irq_enabled) n->cpu.irq_line = 1;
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
    return n->prg[n->prg_map[(a - 0x8000) >> 13] + (a & 0x1FFF)];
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
    if (a >= 0x8000) mapper_write(n, a, v);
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

static int in_window(const nes *n, uint16_t pc) {
    switch (n->mapper) {
    case 2: return pc >= 0x8000 && pc < 0xC000;
    case 4: return pc >= 0x8000 && pc < 0xE000;
    case 7: return pc >= 0x8000;
    default: return 0;
    }
}

static uint32_t key_for(const nes *n, uint16_t pc) {
    if (in_window(n, pc)) return PG_KEY(current_bank(n, pc) + 1, pc);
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
static int hook_bank(m6502 *z) { return current_bank((nes *)z->userdata, z->pc); }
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
    if (mapper != 0 && mapper != 2 && mapper != 4 && mapper != 7) {
        *error = "This cartridge type is not supported yet (NROM, UxROM, MMC3 and AxROM only)";
        return NULL;
    }
    if (mapper == 0 && prg_banks != 1 && prg_banks != 2) { *error = "Unexpected PRG size for an NROM cartridge"; return NULL; }
    if (mapper == 2 && (prg_banks < 2 || prg_banks > 16)) { *error = "Unexpected PRG size for a UxROM cartridge"; return NULL; }
    if (mapper == 4 && (prg_banks < 2 || prg_banks > 32 || (prg_banks & (prg_banks - 1)))) { *error = "Unexpected PRG size for an MMC3 cartridge"; return NULL; }
    if (mapper == 7 && (prg_banks < 2 || prg_banks > 16 || (prg_banks & 1))) { *error = "Unexpected PRG size for an AxROM cartridge"; return NULL; }
    if (mapper != 4 && chr_banks > 1) { *error = "Unexpected CHR size for this cartridge"; return NULL; }
    if (mapper == 4 && chr_banks > 32) { *error = "Unexpected CHR size for an MMC3 cartridge"; return NULL; }
    int need = 16 + trainer + prg_banks * 0x4000 + chr_banks * 0x2000;
    if (size < need) { *error = "The ROM file is shorter than its header says"; return NULL; }

    nes *n = (nes *)calloc(1, sizeof *n);
    if (!n) { *error = "Out of memory"; return NULL; }
    n->mapper = mapper;
    n->prg_banks = prg_banks;
    n->prg_size = prg_banks * 0x4000;
    n->prg = (uint8_t *)malloc((size_t)n->prg_size);
    n->missed = (uint8_t *)calloc((size_t)(window_banks(n) + 1) * 65536 / 8, 1);
    if (!n->prg || !n->missed) { nes_destroy(n); *error = "Out of memory"; return NULL; }
    memcpy(n->prg, img + 16 + trainer, (size_t)n->prg_size);
    if (chr_banks) {
        n->chr_size = chr_banks * 0x2000;
        n->chr = (uint8_t *)malloc((size_t)n->chr_size);
        if (!n->chr) { nes_destroy(n); *error = "Out of memory"; return NULL; }
        memcpy(n->chr, img + 16 + trainer + n->prg_size, (size_t)n->chr_size);
    } else {
        n->chr = n->chr_ram_buf;
        n->chr_size = 0x2000;
        n->chr_ram = 1;
    }
    n->mirror = (img[6] & 8) ? 4 : (img[6] & 1) ? 1 : 0;
    if (mapper == 7) n->mirror = 2;
    // NES 2.0 timing byte (12) or iNES byte 9: PAL cartridge
    n->pal = nes2 ? (img[12] & 3) == 1 : (clean_tail && (img[9] & 1));
    return n;
}

void nes_destroy(nes *n) {
    if (!n) return;
    pg_native_free(&n->native);
    free(n->prg);
    if (n->chr != n->chr_ram_buf) free(n->chr);
    free(n->missed);
    free(n);
}

void nes_reset(nes *n) {
    memset(n->ram, 0, sizeof n->ram);
    memset(n->vram, 0, sizeof n->vram);
    memset(n->oam, 0, sizeof n->oam);
    memset(n->palette, 0, sizeof n->palette);
    n->prg_bank = 0;
    n->mmc3_select = 0;
    memset(n->mmc3_regs, 0, sizeof n->mmc3_regs);
    n->mmc3_regs[6] = 0; n->mmc3_regs[7] = 1;
    n->irq_latch = n->irq_counter = n->irq_reload = n->irq_enabled = 0;
    for (int i = 0; i < 8; i++) n->chr_map[i] = (uint32_t)i * 0x400;
    if (n->mapper == 7) n->mirror = 2;
    update_maps(n);
    n->ctrl = n->mask = n->status = n->oam_addr = 0;
    n->v = n->t = 0;
    n->fine_x = n->w = n->read_buffer = 0;
    n->apu.read = dmc_read;
    n->apu.user = n;
    n->apu.out = n->samples;
    n->apu.out_cap = NES_MAX_SAMPLES;
    pg_apu_init(&n->apu, n->pal ? 1662607.0 : CPU_HZ, NES_AUDIO_RATE);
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
    pg_window win = {0x8000, 0xBFFF, window_banks(n)};
    if (n->mapper == 2 || n->mapper == 4 || n->mapper == 7) {
        cfg.window = &win;
        cfg.bank_write_threshold = 0x8000;
    }
    // Interrupts can arrive between any two instructions (scanline IRQs, NMI
    // enabled during vblank): check where the interpreter does.
    cfg.irq_every_instruction = 1;
    if (n->mapper == 4) {
        win.hi = 0xDFFF;           // three 8 KB slots, banked separately; E000 is fixed
        cfg.slot_size = 0x2000;
    }
    if (n->mapper == 7) win.hi = 0xFFFF;  // the whole 32 KB switches
    double t0 = now_ms();
    pg_recomp_result res;
    int rc = pg_m6502_recompile(&cfg, &res);
    if (!rc && res.instructions > 150000 && cfg.window) {
        // Guessing banks found mostly data: keep to what's known and learned.
        free(res.source);
        cfg.no_bank_guess = 1;
        rc = pg_m6502_recompile(&cfg, &res);
    }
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

static unsigned long dot_to_cpu(const nes *n, unsigned long dot) {
    return n->pal ? dot * 5 / 16 : dot / 3;
}

static void run_cpu(nes *n, unsigned long until) {
    m6502 *z = &n->cpu;
    if (n->native_ok) ((m6502_run_fn)n->native.run)(z, until);
    else while (z->cyc < until) m6502_step(z);
}

int nes_run_frame(nes *n, uint32_t *pixels, int16_t *audio) {
    // PAL consoles: 312 lines and a CPU at a sixteenth of the master clock
    // (3.2 PPU dots per CPU cycle) instead of 262 lines and 3 dots.
    int lines = n->pal ? 312 : LINES, prerender = lines - 1;
    unsigned long dot0 = n->frames * (unsigned long)(DOTS_PER_LINE * lines);
    n->apu.out_count = 0;
    for (int line = 0; line < lines; line++) {
        unsigned long line_dot = dot0 + (unsigned long)line * DOTS_PER_LINE;
        if (line == 241) {
            n->status |= 0x80;
            // The instruction in progress when vblank starts still completes
            // before the NMI is taken, and can read the new flag. Games that
            // poll $2002 with NMI on (Pro Wrestling) depend on that window.
            run_cpu(n, n->cpu.cyc + 1);
            if (n->ctrl & 0x80) n->cpu.nmi_pending = 1;
        }
        if (line == prerender) n->status &= 0x1F;
        int rendering = (n->mask & 0x18) != 0;
        run_cpu(n, dot_to_cpu(n, line_dot + 256));
        if (line < 240) {
            if (rendering) render_line(n, line);
            else blank_line(n, line);
        }
        if (rendering && (line < 240 || line == prerender)) {
            if (n->mapper == 4) mmc3_scanline(n);
            increment_y(n);
            n->v = (uint16_t)((n->v & ~0x041F) | (n->t & 0x041F));
            if (line == prerender) n->v = (uint16_t)((n->v & ~0x7BE0) | (n->t & 0x7BE0));
        }
        run_cpu(n, dot_to_cpu(n, line_dot + DOTS_PER_LINE));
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
    uint32_t keys = (uint32_t)(window_banks(n) + 1) << 16;
    for (uint32_t k = 0; k < keys && c < max; k++)
        if (n->missed[k >> 3] & (1 << (k & 7))) out[c++] = k;
    return c;
}

uint8_t nes_peek(nes *n, uint32_t a) {
    if (a < 0x2000) return n->ram[a & 0x7FF];
    if (a >= 0x6000 && a < 0x8000) return n->prg_ram[a & 0x1FFF];
    return 0;
}
