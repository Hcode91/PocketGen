// Super Nintendo board. See snes.h.
#define _POSIX_C_SOURCE 200809L
#include "snes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/w65recomp.h"

#define MASTER_HZ 21477272ULL
#define SPC_HZ 1024000ULL
#define LINE_CLOCKS 1364
#define LINES 262
#define FRAME_CLOCKS ((unsigned long)LINE_CLOCKS * LINES)
#define MISSED_CAP (1 << 17)

extern const char pg_w65rt_text[];

typedef void (*w65_run_fn)(w65 *z, unsigned long until);

// PocketGen's own SPC700 boot program, in place of the console's IPL ROM. It
// speaks the same upload protocol: $AA/$BB on ports 0/1, wait for $CC, then
// blocks of bytes acknowledged through port 0, and a jump when port 1 is 0.
static const uint8_t boot_rom[64] = {
    0xCD, 0xEF,              // FFC0 mov x,#$ef
    0xBD,                    // FFC2 mov sp,x
    0x8D, 0x00,              // FFC3 mov y,#0
    0xDB, 0x00,              // FFC5 mov $00+x,y   clear $01-$EF
    0x1D,                    // FFC7 dec x
    0xD0, 0xFB,              // FFC8 bne $FFC5
    0x8F, 0xAA, 0xF4,        // FFCA mov $f4,#$aa
    0x8F, 0xBB, 0xF5,        // FFCD mov $f5,#$bb
    0x78, 0xCC, 0xF4,        // FFD0 cmp $f4,#$cc
    0xD0, 0xFB,              // FFD3 bne $FFD0
    0xBA, 0xF6,              // FFD5 movw ya,$f6   block: destination
    0xDA, 0x00,              // FFD7 movw $00,ya
    0xBA, 0xF4,              // FFD9 movw ya,$f4   A = port 0, Y = port 1
    0xC4, 0xF4,              // FFDB mov $f4,a     acknowledge
    0xDD,                    // FFDD mov a,y
    0xF0, 0x1B,              // FFDE beq $FFFB     port 1 = 0: run it
    0xEB, 0xF4,              // FFE0 mov y,$f4     wait for index 0
    0xD0, 0xFC,              // FFE2 bne $FFE0
    0x7E, 0xF4,              // FFE4 cmp y,$f4     byte loop
    0xD0, 0x0B,              // FFE6 bne $FFF3
    0xE4, 0xF5,              // FFE8 mov a,$f5
    0xCB, 0xF4,              // FFEA mov $f4,y
    0xD7, 0x00,              // FFEC mov [$00]+y,a
    0xFC,                    // FFEE inc y
    0xD0, 0xF3,              // FFEF bne $FFE4
    0xAB, 0x01,              // FFF1 inc $01
    0x10, 0xEF,              // FFF3 bpl $FFE4     index not there yet
    0x7E, 0xF4,              // FFF5 cmp y,$f4
    0x10, 0xEB,              // FFF7 bpl $FFE4
    0x2F, 0xDA,              // FFF9 bra $FFD5     index jumped ahead: next block
    0x1F, 0x00, 0x00,        // FFFB jmp [$0000+x]
    0xC0, 0xFF,              // FFFE reset vector
};

// ---------------------------------------------------------------------------
// Sound unit

static void spc_tick(snes *s, int n) {
    s->dsp_phase += n;
    while (s->dsp_phase >= 32) {
        s->dsp_phase -= 32;
        int16_t l, r;
        snes_dsp_sample(&s->dsp, &l, &r);
        if (s->sample_count < SNES_MAX_SAMPLES) s->samples[s->sample_count++] = (int16_t)((l + r) / 2);
    }
    for (int t = 0; t < 3; t++) {
        int period = t == 2 ? 16 : 128;
        s->timer_tick[t] += n;
        while (s->timer_tick[t] >= period) {
            s->timer_tick[t] -= period;
            if (s->spc_control & (1 << t)) {
                s->timer_stage[t]++;
                if (s->timer_stage[t] == s->timer_target[t]) {
                    s->timer_stage[t] = 0;
                    s->timer_out[t] = (uint8_t)((s->timer_out[t] + 1) & 15);
                }
            }
        }
    }
}

static void apu_catch_up(snes *s) {
    unsigned long now = s->cpu.cyc;
    if (now <= s->apu_master) return;
    s->spc_due += (int64_t)(now - s->apu_master) * (int64_t)SPC_HZ;
    s->apu_master = now;
    while (s->spc_due > 0) {
        int n = s->spc.halted ? 2 : spc700_exec(&s->spc);
        spc_tick(s, n);
        s->spc_due -= (int64_t)n * (int64_t)MASTER_HZ;
    }
}

static uint8_t spc_read(void *u, uint16_t a) {
    snes *s = (snes *)u;
    if (a >= 0xF0 && a <= 0xFF) {
        switch (a) {
        case 0xF2: return s->dsp_addr;
        case 0xF3: return snes_dsp_read(&s->dsp, s->dsp_addr);
        case 0xF4: case 0xF5: case 0xF6: case 0xF7: return s->port_in[a - 0xF4];
        case 0xF8: case 0xF9: return s->aram[a];
        case 0xFD: case 0xFE: case 0xFF: {
            uint8_t v = s->timer_out[a - 0xFD];
            s->timer_out[a - 0xFD] = 0;
            return v;
        }
        default: return 0;
        }
    }
    if (a >= 0xFFC0 && (s->spc_control & 0x80)) return boot_rom[a - 0xFFC0];
    return s->aram[a];
}

static void spc_write(void *u, uint16_t a, uint8_t v) {
    snes *s = (snes *)u;
    if (a >= 0xF0 && a <= 0xFF) {
        switch (a) {
        case 0xF1:
            for (int t = 0; t < 3; t++)
                if (!(s->spc_control & (1 << t)) && (v & (1 << t))) { s->timer_stage[t] = 0; s->timer_out[t] = 0; }
            if (v & 0x10) s->port_in[0] = s->port_in[1] = 0;
            if (v & 0x20) s->port_in[2] = s->port_in[3] = 0;
            s->spc_control = v;
            break;
        case 0xF2: s->dsp_addr = v; break;
        case 0xF3: snes_dsp_write(&s->dsp, s->dsp_addr, v); break;
        case 0xF4: case 0xF5: case 0xF6: case 0xF7: s->port_out[a - 0xF4] = v; break;
        case 0xFA: case 0xFB: case 0xFC: s->timer_target[a - 0xFA] = v; break;
        }
    }
    s->aram[a] = v;
}

// ---------------------------------------------------------------------------
// Memory map

static void build_map(snes *s) {
    int fast = s->memsel & 1;
    for (int b = 0; b < 256; b++) {
        for (int k = 0; k < 8; k++) {
            int idx = b * 8 + k;
            uint32_t addr = (uint32_t)k * 0x2000;
            uint8_t *r = NULL, *w = NULL;
            int speed = 8;
            int sys = !(b & 0x40);  // banks 00-3F and 80-BF
            if (b == 0x7E || b == 0x7F) {
                r = w = s->wram + (uint32_t)(b - 0x7E) * 0x10000 + addr;
            } else if (sys && k == 0) {
                r = w = s->wram + addr;
            } else if (sys && (k == 1 || k == 2)) {
                speed = 6;  // I/O (the $4000-$41FF slow range is charged when accessed)
            } else if (sys && k == 3) {
                if (s->hirom && s->sram && (b & 0x7F) >= 0x20 && (b & 0x7F) < 0x40)
                    r = w = s->sram + ((((uint32_t)(b & 0x1F)) * 0x2000) & (s->sram_size - 1));
            } else {
                uint32_t off;
                if (s->hirom) off = (uint32_t)(b & 0x3F) * 0x10000 + addr;
                else {
                    int sram_bank = !sys && ((b & 0x7F) >= 0x70);
                    if (k < 4 && sram_bank && s->sram) {
                        uint32_t so = ((uint32_t)(b & 0x0F) * 0x8000 + addr) & (s->sram_size - 1);
                        r = w = s->sram + so;
                        goto done;
                    }
                    off = (uint32_t)(b & 0x7F) * 0x8000 + (addr & 0x7FFF);
                }
                r = s->rom + off % s->rom_size;
                if (b & 0x80) speed = fast ? 6 : 8;
            }
        done:
            s->rmap[idx] = r;
            s->wmap[idx] = w;
            s->speed[idx] = (uint8_t)speed;
        }
        // cost of a ROM byte in this bank, for recompiled code (it only runs from ROM)
        s->cpu.romclk[b] = (b & 0x80) && fast ? 6 : 8;
    }
}

static uint8_t io_read(snes *s, uint32_t a);
static void io_write(snes *s, uint32_t a, uint8_t v);

static int is_io(uint32_t a) {
    uint16_t ad = (uint16_t)a;
    return !(a & 0x400000) && ad >= 0x2000 && ad < 0x6000;
}

// Bus access without timing (DMA and the CPU's own accesses).
static uint8_t mem_read(snes *s, uint32_t a) {
    uint8_t *p = s->rmap[a >> 13];
    if (p) return s->open_bus = p[a & 0x1FFF];
    if (is_io(a)) return s->open_bus = io_read(s, a);
    return s->open_bus;
}
static void mem_write(snes *s, uint32_t a, uint8_t v) {
    uint8_t *p = s->wmap[a >> 13];
    if (p) { p[a & 0x1FFF] = v; return; }
    if (is_io(a)) io_write(s, a, v);
}

static inline int io_speed(uint32_t a) { uint16_t ad = (uint16_t)a; return (ad >= 0x4000 && ad < 0x4200) ? 12 : 6; }

static uint8_t bus_read(void *u, uint32_t a) {
    snes *s = (snes *)u;
    int idx = (int)(a >> 13);
    uint8_t *p = s->rmap[idx];
    if (p) { s->cpu.cyc += s->speed[idx]; return s->open_bus = p[a & 0x1FFF]; }
    // Open bus is the last byte the CPU put on the bus. Recompiled code doesn't fetch its
    // instruction bytes, so take the one the interpreter would have fetched last for the usual
    // absolute access: the address's high byte.
    s->open_bus = (uint8_t)(a >> 8);
    if (is_io(a)) { s->cpu.cyc += (unsigned long)io_speed(a); return s->open_bus = io_read(s, a); }
    s->cpu.cyc += s->speed[idx];
    return s->open_bus;
}
static void bus_write(void *u, uint32_t a, uint8_t v) {
    snes *s = (snes *)u;
    int idx = (int)(a >> 13);
    uint8_t *p = s->wmap[idx];
    if (p) { s->cpu.cyc += s->speed[idx]; p[a & 0x1FFF] = v; return; }
    if (is_io(a)) { s->cpu.cyc += (unsigned long)io_speed(a); io_write(s, a, v); return; }
    s->cpu.cyc += s->speed[idx];
}

// ---------------------------------------------------------------------------
// DMA

static const uint8_t unit_len[8] = {1, 2, 2, 4, 4, 4, 2, 4};
static const uint8_t unit_ofs[8][4] = {
    {0, 0, 0, 0}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1}, {0, 1, 2, 3}, {0, 1, 0, 1}, {0, 0, 0, 0}, {0, 0, 1, 1},
};

static uint8_t bbus_read(snes *s, uint8_t b) { return io_read(s, 0x2100u | b); }
static void bbus_write(snes *s, uint8_t b, uint8_t v) { io_write(s, 0x2100u | b, v); }

static void transfer(snes *s, snes_dma *d, uint32_t aa, int k) {
    uint8_t b = (uint8_t)(d->bbad + unit_ofs[d->dmap & 7][k & 3]);
    if (d->dmap & 0x80) mem_write(s, aa, bbus_read(s, b));
    else bbus_write(s, b, mem_read(s, aa));
    s->cpu.cyc += 8;
}

static void dma_run(snes *s, uint8_t mask) {
    s->cpu.cyc += 12;
    for (int ch = 0; ch < 8; ch++) {
        if (!(mask & (1 << ch))) continue;
        snes_dma *d = &s->dma[ch];
        s->cpu.cyc += 8;
        int k = 0;
        do {
            transfer(s, d, (uint32_t)d->a1b << 16 | d->a1t, k++);
            if (!(d->dmap & 0x08)) d->a1t = (uint16_t)(d->a1t + ((d->dmap & 0x10) ? -1 : 1));
            d->das--;
        } while (d->das);
    }
}

static void hdma_load(snes *s, snes_dma *d) {
    d->ntrl = mem_read(s, (uint32_t)d->a1b << 16 | d->a2a);
    d->a2a++;
    if (d->dmap & 0x40) {
        uint16_t lo = mem_read(s, (uint32_t)d->a1b << 16 | d->a2a);
        d->a2a++;
        uint16_t hi = mem_read(s, (uint32_t)d->a1b << 16 | d->a2a);
        d->a2a++;
        d->das = (uint16_t)(lo | hi << 8);
        s->cpu.cyc += 16;
    }
    s->cpu.cyc += 8;
    d->hdma_on = d->ntrl != 0;
    d->hdma_do = 1;
}

static void hdma_init(snes *s) {
    for (int ch = 0; ch < 8; ch++) {
        snes_dma *d = &s->dma[ch];
        d->hdma_on = 0;
        if (!(s->hdmaen & (1 << ch))) continue;
        d->a2a = d->a1t;
        hdma_load(s, d);
    }
}

static void hdma_line(snes *s) {
    int any = 0;
    for (int ch = 0; ch < 8; ch++) {
        snes_dma *d = &s->dma[ch];
        if (!d->hdma_on || !(s->hdmaen & (1 << ch))) continue;
        any = 1;
        s->cpu.cyc += 8;
        if (d->hdma_do) {
            int n = unit_len[d->dmap & 7];
            for (int k = 0; k < n; k++) {
                uint32_t aa;
                if (d->dmap & 0x40) { aa = (uint32_t)d->dasb << 16 | d->das; d->das++; }
                else { aa = (uint32_t)d->a1b << 16 | d->a2a; d->a2a++; }
                transfer(s, d, aa, k);
            }
        }
        d->ntrl--;
        d->hdma_do = (d->ntrl & 0x80) != 0;
        if (!(d->ntrl & 0x7F)) hdma_load(s, d);
    }
    if (any) s->cpu.cyc += 18;
}

// ---------------------------------------------------------------------------
// I/O registers

static unsigned long dot_now(snes *s) { return (s->cpu.cyc - s->line_start) >> 2; }

static void latch_counters(snes *s) {
    unsigned long dot = dot_now(s);
    s->ppu.hcount = (uint16_t)(dot > 339 ? 339 : dot);
    s->ppu.vcount = (uint16_t)s->line;
    s->ppu.stat78 |= 0x40;
}

static uint8_t io_read(snes *s, uint32_t a) {
    uint16_t ad = (uint16_t)a;
    if (ad >= 0x2100 && ad < 0x2200) {
        if (ad == 0x2137) { if (s->wrio & 0x80) latch_counters(s); return s->open_bus; }
        if (ad >= 0x2134 && ad < 0x2140) return snes_ppu_read(s, ad);
        if (ad >= 0x2140 && ad < 0x2180) { apu_catch_up(s); return s->port_out[ad & 3]; }
        if (ad == 0x2180) { uint8_t v = s->wram[s->wram_addr]; s->wram_addr = (s->wram_addr + 1) & 0x1FFFF; return v; }
        return s->open_bus;
    }
    if (ad == 0x4016 || ad == 0x4017) {
        int p = ad & 1;
        uint8_t bit = (uint8_t)(s->joy_shift[p] >> 31 & 1);
        if (!s->joy_strobe) s->joy_shift[p] = s->joy_shift[p] << 1 | 1;
        return (uint8_t)((s->open_bus & 0xFC) | bit | (p ? 0x1C : 0));
    }
    if (ad >= 0x4300 && ad < 0x4380) {
        snes_dma *d = &s->dma[(ad >> 4) & 7];
        switch (ad & 15) {
        case 0: return d->dmap;
        case 1: return d->bbad;
        case 2: return (uint8_t)d->a1t;
        case 3: return (uint8_t)(d->a1t >> 8);
        case 4: return d->a1b;
        case 5: return (uint8_t)d->das;
        case 6: return (uint8_t)(d->das >> 8);
        case 7: return d->dasb;
        case 8: return (uint8_t)d->a2a;
        case 9: return (uint8_t)(d->a2a >> 8);
        case 10: return d->ntrl;
        case 11: case 15: return d->unused;
        default: return s->open_bus;
        }
    }
    switch (ad) {
    case 0x4210: { uint8_t v = (uint8_t)(s->rdnmi | 0x02 | (s->open_bus & 0x70)); s->rdnmi = 0; return v; }
    case 0x4211: { uint8_t v = (uint8_t)(s->timeup | (s->open_bus & 0x7F)); s->timeup = 0; s->cpu.irq = 0; return v; }
    case 0x4212: {
        unsigned long dot = dot_now(s);
        uint8_t v = (uint8_t)((s->in_vblank ? 0x80 : 0) | ((dot >= 274 || dot < 1) ? 0x40 : 0) |
                              (s->cpu.cyc < s->joy_busy_until ? 1 : 0) | (s->open_bus & 0x3E));
        return v;
    }
    case 0x4213: return 0xFF;
    case 0x4214: return (uint8_t)s->rddiv;
    case 0x4215: return (uint8_t)(s->rddiv >> 8);
    case 0x4216: return (uint8_t)s->rdmpy;
    case 0x4217: return (uint8_t)(s->rdmpy >> 8);
    case 0x4218: case 0x4219: case 0x421A: case 0x421B: case 0x421C: case 0x421D: case 0x421E: case 0x421F:
        return (uint8_t)(s->joy[(ad - 0x4218) >> 1] >> ((ad & 1) * 8));
    }
    return s->open_bus;
}

static void io_write(snes *s, uint32_t a, uint8_t v) {
    uint16_t ad = (uint16_t)a;
    if (ad >= 0x2100 && ad < 0x2200) {
        if (ad < 0x2140) { snes_ppu_write(s, ad, v); return; }
        if (ad < 0x2180) { apu_catch_up(s); s->port_in[ad & 3] = v; return; }
        switch (ad) {
        case 0x2180: s->wram[s->wram_addr] = v; s->wram_addr = (s->wram_addr + 1) & 0x1FFFF; break;
        case 0x2181: s->wram_addr = (s->wram_addr & 0x1FF00) | v; break;
        case 0x2182: s->wram_addr = (s->wram_addr & 0x100FF) | (uint32_t)v << 8; break;
        case 0x2183: s->wram_addr = (s->wram_addr & 0x0FFFF) | (uint32_t)(v & 1) << 16; break;
        }
        return;
    }
    if (ad == 0x4016) {
        s->joy_strobe = v & 1;
        if (s->joy_strobe) {
            s->joy_shift[0] = (s->inputs & 0xFFFF) << 16 | 0xFFFF;
            s->joy_shift[1] = (s->inputs & 0xFFFF0000u) | 0xFFFF;
        }
        return;
    }
    if (ad >= 0x4300 && ad < 0x4380) {
        snes_dma *d = &s->dma[(ad >> 4) & 7];
        switch (ad & 15) {
        case 0: d->dmap = v; break;
        case 1: d->bbad = v; break;
        case 2: d->a1t = (uint16_t)((d->a1t & 0xFF00) | v); break;
        case 3: d->a1t = (uint16_t)((d->a1t & 0x00FF) | v << 8); break;
        case 4: d->a1b = v; break;
        case 5: d->das = (uint16_t)((d->das & 0xFF00) | v); break;
        case 6: d->das = (uint16_t)((d->das & 0x00FF) | v << 8); break;
        case 7: d->dasb = v; break;
        case 8: d->a2a = (uint16_t)((d->a2a & 0xFF00) | v); break;
        case 9: d->a2a = (uint16_t)((d->a2a & 0x00FF) | v << 8); break;
        case 10: d->ntrl = v; break;
        case 11: case 15: d->unused = v; break;
        }
        return;
    }
    switch (ad) {
    case 0x4200:
        if (!(s->nmitimen & 0x80) && (v & 0x80) && (s->rdnmi & 0x80)) s->cpu.nmi = 1;
        s->nmitimen = v;
        if (!(v & 0x30)) { s->timeup = 0; s->cpu.irq = 0; }
        break;
    case 0x4201:
        if ((s->wrio & 0x80) && !(v & 0x80)) latch_counters(s);
        s->wrio = v;
        break;
    case 0x4202: s->wrmpya = v; break;
    case 0x4203: s->rdmpy = (uint16_t)(s->wrmpya * v); s->rddiv = v; break;
    case 0x4204: s->wrdiv = (uint16_t)((s->wrdiv & 0xFF00) | v); break;
    case 0x4205: s->wrdiv = (uint16_t)((s->wrdiv & 0x00FF) | v << 8); break;
    case 0x4206:
        if (!v) { s->rddiv = 0xFFFF; s->rdmpy = s->wrdiv; }
        else { s->rddiv = (uint16_t)(s->wrdiv / v); s->rdmpy = (uint16_t)(s->wrdiv % v); }
        break;
    case 0x4207: s->htime = (uint16_t)((s->htime & 0x100) | v); break;
    case 0x4208: s->htime = (uint16_t)((s->htime & 0xFF) | (v & 1) << 8); break;
    case 0x4209: s->vtime = (uint16_t)((s->vtime & 0x100) | v); break;
    case 0x420A: s->vtime = (uint16_t)((s->vtime & 0xFF) | (v & 1) << 8); break;
    case 0x420B: if (v) dma_run(s, v); break;
    case 0x420C: s->hdmaen = v; break;
    case 0x420D: if ((v & 1) != (s->memsel & 1)) { s->memsel = v; build_map(s); } else s->memsel = v; break;
    }
}

// ---------------------------------------------------------------------------
// Hooks for recompiled code

static int rom_offset(snes *s, uint32_t a, uint32_t *off) {
    uint8_t *p = s->rmap[a >> 13];
    if (!p || p < s->rom || p >= s->rom + s->rom_size) return 0;
    *off = (uint32_t)(p - s->rom) + (a & 0x1FFF);
    return 1;
}

static void hook_fallback(w65 *z) {
    snes *s = (snes *)z->userdata;
    if (!z->e && !z->waiting && !z->stopped) {
        s->interp_steps++;
        uint32_t off, a = (uint32_t)z->pbr << 16 | z->pc;
        if (rom_offset(s, a, &off) && s->missed_count < MISSED_CAP / 2) {
            uint32_t key = (uint32_t)((z->p >> 4) & 3) << 24 | a;
            uint32_t h = (key * 2654435761u) & (MISSED_CAP - 1);
            while (s->missed[h] && s->missed[h] != key + 1) h = (h + 1) & (MISSED_CAP - 1);
            if (!s->missed[h]) { s->missed[h] = key + 1; s->missed_count++; }
        }
    }
    w65_step(z);
}
static int hook_bank(w65 *z) { (void)z; return 0; }
static void hook_irq(w65 *z) { w65_take_irq(z); }

static int fetch(void *user, uint32_t a) {
    snes *s = (snes *)user;
    uint32_t off;
    if (!rom_offset(s, a, &off)) return -1;
    return s->rom[off];
}

// ---------------------------------------------------------------------------

static uint32_t crc32_of(const uint8_t *p, uint32_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

static int header_score(const uint8_t *rom, uint32_t size, uint32_t at, int hi) {
    if (at + 0x40 > size) return -100;
    const uint8_t *h = rom + at;
    int score = 0;
    uint16_t chk = (uint16_t)(h[0x1E] | h[0x1F] << 8), cmp = (uint16_t)(h[0x1C] | h[0x1D] << 8);
    if ((uint16_t)(chk + cmp) == 0xFFFF) score += 4;
    uint8_t map = h[0x15];
    if (hi && (map & 0xEF) == 0x21) score += 3;
    if (!hi && (map & 0xEF) == 0x20) score += 3;
    uint16_t reset = (uint16_t)(h[0x3C] | h[0x3D] << 8);
    if (reset >= 0x8000) score += 2;
    if (h[0x16] < 0x08) score += 1;
    if (h[0x17] >= 0x07 && h[0x17] <= 0x0D) score += 1;
    for (int i = 0; i < 21; i++) if (h[i] < 0x20 || h[i] > 0x7E) { score -= 1; break; }
    return score;
}

snes *snes_create(const uint8_t *image, int size, const char **error) {
    if (size % 1024 == 512) { image += 512; size -= 512; }  // copier header
    if (size < 0x8000 || size > 0x600000) { *error = "This doesn't look like a Super Nintendo cartridge (.sfc/.smc)"; return NULL; }
    int lo = header_score(image, (uint32_t)size, 0x7FC0, 0), hi = header_score(image, (uint32_t)size, 0xFFC0, 1);
    if (lo < 4 && hi < 4) { *error = "No Super Nintendo cartridge header found"; return NULL; }
    snes *s = (snes *)calloc(1, sizeof *s);
    if (!s) { *error = "Out of memory"; return NULL; }
    s->hirom = hi > lo;
    s->rom_size = (uint32_t)size;
    s->rom = (uint8_t *)malloc((size_t)size);
    s->missed = (uint32_t *)calloc(MISSED_CAP, sizeof(uint32_t));
    const uint8_t *h = image + (s->hirom ? 0xFFC0 : 0x7FC0);
    if (h[0x18] && h[0x18] <= 7) {
        s->sram_size = 1024u << h[0x18];
        s->sram = (uint8_t *)calloc(s->sram_size, 1);
    }
    if (!s->rom || !s->missed || (s->sram_size && !s->sram)) { snes_destroy(s); *error = "Out of memory"; return NULL; }
    memcpy(s->rom, image, (size_t)size);
    return s;
}

void snes_destroy(snes *s) {
    if (!s) return;
    pg_native_free(&s->native);
    free(s->rom);
    free(s->sram);
    free(s->missed);
    free(s);
}

uint32_t snes_crc(snes *s) { return crc32_of(s->rom, s->rom_size); }

void snes_reset(snes *s) {
    memset(s->wram, 0x55, sizeof s->wram);
    s->wram_addr = 0;
    s->memsel = 0;
    snes_ppu_reset(&s->ppu);
    memset(s->dma, 0xFF, sizeof s->dma);
    for (int ch = 0; ch < 8; ch++) s->dma[ch].hdma_on = s->dma[ch].hdma_do = 0;
    s->hdmaen = 0;
    s->nmitimen = s->rdnmi = s->timeup = 0;
    s->wrio = 0xFF;
    s->htime = s->vtime = 0x1FF;
    s->joy_strobe = 0;
    s->frames = 0;
    s->line = 0;
    s->line_start = 0;
    s->in_vblank = 0;
    w65 *c = &s->cpu;
    memset(c, 0, sizeof *c);
    c->userdata = s;
    c->read = bus_read;
    c->write = bus_write;
    c->ioclk = 6;
    build_map(s);
    w65_reset(c);
    c->cyc = 0;
    // sound unit
    memset(s->aram, 0, sizeof s->aram);
    memset(s->port_in, 0, sizeof s->port_in);
    memset(s->port_out, 0, sizeof s->port_out);
    s->spc_control = 0x80;
    s->dsp_addr = 0;
    memset(s->timer_target, 0, sizeof s->timer_target);
    memset(s->timer_stage, 0, sizeof s->timer_stage);
    memset(s->timer_out, 0, sizeof s->timer_out);
    memset(s->timer_tick, 0, sizeof s->timer_tick);
    s->spc_due = 0;
    s->apu_master = 0;
    s->dsp_phase = 0;
    snes_dsp_reset(&s->dsp, s->aram);
    spc700 *p = &s->spc;
    memset(p, 0, sizeof *p);
    p->userdata = s;
    p->read = spc_read;
    p->write = spc_write;
    p->pc = 0xFFC0;
    p->sp = 0xEF;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int snes_recompile(snes *s, const uint32_t *extra, int extra_count, int check_each_insn) {
    pg_native_free(&s->native);
    s->native_ok = 0;
    int n = extra_count > 0 ? extra_count : 0;
    uint32_t *entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(32 + n));
    if (!entries) { snprintf(s->status, sizeof s->status, "Out of memory"); return 0; }
    int en = 0;
    // reset and the native-mode vectors; an interrupt keeps the widths it found
    static const uint16_t vecs[] = {0xFFFC, 0xFFEA, 0xFFEE, 0xFFE6, 0xFFE4};
    for (unsigned i = 0; i < sizeof vecs / sizeof vecs[0]; i++) {
        uint32_t va = vecs[i];
        int lo = fetch(s, va), hi = fetch(s, va + 1);
        if (lo < 0 || hi < 0) continue;
        uint16_t t = (uint16_t)(lo | hi << 8);
        for (int mx = 0; mx < 4; mx++) {
            if (i == 0 && mx != 3) continue;
            entries[en++] = (uint32_t)mx << 24 | t;
        }
    }
    for (int i = 0; i < n; i++) entries[en++] = extra[i];
    double t0 = now_ms();
    pg_w65_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.fetch = fetch;
    cfg.user = s;
    cfg.entries = entries;
    cfg.entry_count = en;
    cfg.check_every_instruction = check_each_insn;
    pg_recomp_result res;
    int rc = pg_w65_recompile(&cfg, &res);
    free(entries);
    double t1 = now_ms();
    if (rc) { snprintf(s->status, sizeof s->status, "Recompiler failed; using the interpreter"); return 0; }
    pg_native_hooks hooks = {(void *)hook_fallback, (void *)hook_bank, (void *)hook_irq};
    rc = pg_native_build(&s->native, pg_w65rt_text, pg_w65_prelude, res.source, &hooks);
    s->translated = res.instructions;
    free(res.source);
    double t2 = now_ms();
    if (rc) { snprintf(s->status, sizeof s->status, "Native build failed, using the interpreter: %s", s->native.error); return 0; }
    s->native_ok = 1;
    snprintf(s->status, sizeof s->status, "Recompiled %d 65C816 instructions (%.0f ms) and compiled them (%.0f ms)",
             s->translated, t1 - t0, t2 - t1);
    return 1;
}

static uint32_t clean_pad(uint32_t bits) {
    if ((bits & (SNES_LEFT | SNES_RIGHT)) == (SNES_LEFT | SNES_RIGHT)) bits &= ~(uint32_t)(SNES_LEFT | SNES_RIGHT);
    if ((bits & (SNES_UP | SNES_DOWN)) == (SNES_UP | SNES_DOWN)) bits &= ~(uint32_t)(SNES_UP | SNES_DOWN);
    return bits & 0xFFF0;
}

void snes_set_inputs(snes *s, uint32_t bits) {
    s->inputs = clean_pad(bits & 0xFFFF) | clean_pad(bits >> 16) << 16;
}

static void run_cpu(snes *s, unsigned long until) {
    w65 *z = &s->cpu;
    if (z->cyc >= until) return;
    if (s->native_ok) { ((w65_run_fn)s->native.run)(z, until); return; }
    while (z->cyc < until) {
        if (z->stopped) { z->cyc = until; break; }
        if (z->waiting) {
            if (!(z->nmi || z->irq)) { z->cyc = until; break; }
            z->waiting = 0;
        }
        w65_step(z);
    }
}

// The timer IRQ point in this line, in clocks from its start, or -1.
static long irq_point(snes *s) {
    int mode = (s->nmitimen >> 4) & 3;
    if (!mode) return -1;
    if ((mode & 2) && s->line != s->vtime) return -1;
    if (mode == 2) return 10;
    if (s->htime > 339) return -1;
    return (long)s->htime * 4 + 14;
}

int snes_run_frame(snes *s, uint32_t *pixels, int16_t *audio) {
    s->sample_count = 0;
    unsigned long frame_start = s->frames * FRAME_CLOCKS;
    for (int line = 0; line < LINES; line++) {
        unsigned long base = frame_start + (unsigned long)line * LINE_CLOCKS;
        s->line = line;
        s->line_start = base;
        if (line == 0) {
            s->in_vblank = 0;
            s->rdnmi &= 0x7F;
            s->ppu.stat77 = 0;
            s->ppu.frame_odd ^= 1;
            s->vblank_line = (s->ppu.setini & 4) ? 240 : 225;
            hdma_init(s);
        }
        if (line == s->vblank_line) {
            s->in_vblank = 1;
            s->rdnmi |= 0x80;
            if (s->nmitimen & 0x80) s->cpu.nmi = 1;
            snes_ppu_vblank(s);
            if (s->nmitimen & 1) {
                s->joy[0] = (uint16_t)s->inputs;
                s->joy[1] = (uint16_t)(s->inputs >> 16);
                s->joy[2] = s->joy[3] = 0;
                s->joy_busy_until = base + 4224;
            }
        }
        // the rest of the line: DRAM refresh, the timer IRQ, H-blank (draw, HDMA), end
        // in time order: the timer IRQ can come before the refresh or after H-blank
        long irq = irq_point(s);
        long points[3] = {536, irq, 1096};
        int order[3] = {0, 1, 2};
        if (irq >= 0 && irq < 536) { order[0] = 1; order[1] = 0; }
        else if (irq > 1096) { order[1] = 2; order[2] = 1; }
        int fired = 0;
        for (int o = 0; o < 3; o++) {
            int k = order[o];
            if (points[k] < 0) continue;
            run_cpu(s, base + (unsigned long)points[k]);
            if (k == 0) s->cpu.cyc += 40;
            if (k == 1 && !fired && irq_point(s) >= 0) { s->timeup = 0x80; s->cpu.irq = 1; fired = 1; }
            if (k == 2) {
                if (line >= 1 && line <= SNES_H) snes_ppu_render_line(s, line);
                if (line < s->vblank_line) hdma_line(s);
            }
        }
        run_cpu(s, base + LINE_CLOCKS);
        apu_catch_up(s);
    }
    s->frames++;
    memcpy(pixels, s->pixels, sizeof s->pixels);
    memcpy(audio, s->samples, sizeof(int16_t) * (size_t)s->sample_count);
    return s->sample_count;
}

int snes_take_missed(snes *s, uint32_t *out, int max) {
    int c = 0;
    for (int i = 0; i < MISSED_CAP && c < max; i++)
        if (s->missed[i]) out[c++] = s->missed[i] - 1;
    return c;
}

uint8_t snes_peek(snes *s, uint32_t a) {
    if (a >= 0x7E0000 && a < 0x800000) return s->wram[a - 0x7E0000];
    if ((a & 0xFFFF) < 0x2000 && !(a & 0x400000)) return s->wram[a & 0x1FFF];
    return 0;
}
