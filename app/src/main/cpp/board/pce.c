// PC Engine board. See pce.h.
#define _POSIX_C_SOURCE 200809L
#include "pce.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/h6280recomp.h"

#define WPF 1365                     // master clocks per line
#define HSYNC_START (WPF - 237)
#define VIS_X 96                     // inside MAME's visible window (x 64..1151, y 18..259)
#define VIS_Y 19
#define PSG_HZ 3579545.0

typedef void (*h6280_run_fn)(h6280 *z, unsigned long until);
extern const char pg_h6280rt_text[];

enum { V_VSW, V_VDS, V_VDW, V_VCR };
enum { H_HDS, H_HDW, H_HDE, H_HSW };
enum { MAWR, MARR, VxR, CR = 5, RCR, BXR, BYR, MWR, HSR, HDR, VPR, VDW, VCR, DCR, SOUR, DESR, LENR, DVSSR };
#define ST_VD 0x20
#define ST_DV 0x10
#define ST_DS 0x08
#define ST_RR 0x04
#define ST_OR 0x02
#define ST_CR 0x01
#define PIX_SPRITE 0x100
static const int vram_inc[4] = {1, 32, 64, 128};

static void update_irq(pce *p) {
    if (p->vdc_irq) p->cpu.irq_lines |= H_IRQ1;
    else p->cpu.irq_lines &= (uint8_t)~H_IRQ1;
}
static void vdc_irq(pce *p, int on) { p->vdc_irq = on; update_irq(p); }

// ---------------------------------------------------------------------------
// HuC6270 (after MAME's huc6270.cpp)

static void fetch_bat_tile_row(pce_vdc *d) {
    uint16_t bat = d->vram[d->bat_address & 0x7FFF];
    uint16_t pal = (bat >> 8) & 0xF0;
    uint32_t ta = ((uint32_t)(bat & 0x0FFF) << 4) + (uint32_t)d->bat_row;
    uint16_t d1 = d->vram[ta & 0x7FFF];
    uint16_t d2 = (d1 >> 7) & 0x1FE;
    uint16_t d3 = d->vram[(ta + 8) & 0x7FFF];
    uint16_t d4 = (d3 >> 5) & 0x7F8;
    d3 <<= 2;
    for (int i = 7; i >= 0; i--) {
        uint16_t c = (uint16_t)((d1 & 1) | (d2 & 2) | (d3 & 4) | (d4 & 8));
        if (c) c |= pal;
        d->bat_tile_row[i] = c;
        d1 >>= 1; d2 >>= 1; d3 >>= 1; d4 >>= 1;
    }
}

static void add_sprite(pce_vdc *d, int index, int x, int pattern, int line, int flip_x, int palette, int priority, int sat_lsb) {
    if (d->sprites_this_line >= 16) return;
    uint32_t b0, b1, b2, b3;
    if (flip_x) flip_x = 0x0F;
    pattern += (line >> 4) << 1;
    uint32_t pa = ((uint32_t)pattern << 6) + (uint32_t)(line & 0x0F);
    if ((d->mwr & 0x0C) == 0x04) {
        if (!sat_lsb) { b0 = d->vram[pa & 0x7FFF]; b1 = (uint32_t)d->vram[(pa + 0x10) & 0x7FFF] << 1; }
        else { b0 = d->vram[(pa + 0x20) & 0x7FFF]; b1 = (uint32_t)d->vram[(pa + 0x30) & 0x7FFF] << 1; }
        b2 = b3 = 0;
    } else {
        b0 = d->vram[pa & 0x7FFF];
        b1 = (uint32_t)d->vram[(pa + 0x10) & 0x7FFF] << 1;
        b2 = (uint32_t)d->vram[(pa + 0x20) & 0x7FFF] << 2;
        b3 = (uint32_t)d->vram[(pa + 0x30) & 0x7FFF] << 3;
    }
    for (int j = 15; j >= 0; j--) {
        uint8_t data = (uint8_t)((b3 & 8) | (b2 & 4) | (b1 & 2) | (b0 & 1));
        if (data) {
            data |= (uint8_t)(palette << 4);
            int px = x + (j ^ flip_x);
            if (px < 1024) {
                if (!d->sprite_row[px]) d->sprite_row[px] = (uint16_t)((priority ? 0x4000 : 0) | index << 8 | data);
                else if (!(d->sprite_row[px] & 0xFF00)) d->sprite_row[px] |= 0x8000;
            }
        }
        b0 >>= 1; b1 >>= 1; b2 >>= 1; b3 >>= 1;
    }
    d->sprites_this_line++;
}

static void select_sprites(pce *p) {
    pce_vdc *d = &p->vdc;
    static const int cgy_table[4] = {16, 32, 64, 64};
    d->sprites_this_line = 0;
    memset(d->sprite_row, 0, sizeof d->sprite_row);
    d->sprite_row_index = 0x20;
    for (int i = 0; i < 256; i += 4) {
        int cgy = (d->sat[i + 3] >> 12) & 3;
        int height = cgy_table[cgy];
        int line = d->raster_count - 1 - d->sat[i];
        if (line < 0 || line >= height) continue;
        int index = i >> 2, xpos = d->sat[i + 1], pattern = d->sat[i + 2] >> 1;
        int sat_lsb = d->sat[i + 2] & 1, palette = d->sat[i + 3] & 0x0F;
        int priority = (d->sat[i + 3] >> 7) & 1, cgx = (d->sat[i + 3] >> 8) & 1;
        if (cgy & 1) pattern &= ~0x0002;
        if (cgy & 2) pattern &= ~0x0006;
        if (d->sat[i + 3] & 0x8000) line = height - 1 - line;
        int flip = (d->sat[i + 3] >> 11) & 1;
        if (cgx) {
            pattern &= ~0x0001;
            if (flip) {
                add_sprite(d, index, xpos, pattern + 1, line, 1, palette, priority, sat_lsb);
                add_sprite(d, index, xpos + 16, pattern, line, 1, palette, priority, sat_lsb);
            } else {
                add_sprite(d, index, xpos, pattern, line, 0, palette, priority, sat_lsb);
                add_sprite(d, index, xpos + 16, pattern + 1, line, 0, palette, priority, sat_lsb);
            }
        } else {
            add_sprite(d, index, xpos, pattern, line, flip, palette, priority, sat_lsb);
        }
    }
    if (d->sprites_this_line >= 16 && (d->cr & 2)) { d->status |= ST_OR; vdc_irq(p, 1); }
}

static void handle_vblank(pce *p) {
    pce_vdc *d = &p->vdc;
    if (d->vd_triggered) return;
    if (d->cr & 8) { d->status |= ST_VD; vdc_irq(p, 1); }
    if (d->dvssr_written || (d->dcr & 0x10)) {
        for (int i = 0; i < 256; i += 4) {
            d->sat[i] = d->vram[(d->dvssr + i) & 0x7FFF] & 0x3FF;
            d->sat[i + 1] = d->vram[(d->dvssr + i + 1) & 0x7FFF] & 0x3FF;
            d->sat[i + 2] = d->vram[(d->dvssr + i + 2) & 0x7FFF] & 0x7FF;
            d->sat[i + 3] = d->vram[(d->dvssr + i + 3) & 0x7FFF];
        }
        d->dvssr_written = 0;
        if (d->dcr & 1) d->satb_countdown = 4;
    }
    d->vd_triggered = 1;
}

static void next_vert_state(pce *p) {
    pce_vdc *d = &p->vdc;
    switch (d->vert_state) {
    case V_VSW: d->vert_state = V_VDS; d->vert_to_go = ((d->vpr >> 8) & 0xFF) + 2; break;
    case V_VDS:
        d->vert_state = V_VDW;
        d->vert_to_go = (d->vdw & 0x1FF) + 1;
        d->byr_latched = d->byr;
        d->vd_triggered = 0;
        break;
    case V_VDW: d->vert_state = V_VCR; d->vert_to_go = d->vcr & 0xFF; handle_vblank(p); break;
    default: d->vert_state = V_VSW; d->vert_to_go = (d->vpr & 0x1F) + 1; break;
    }
}

static void next_horz_state(pce *p) {
    pce_vdc *d = &p->vdc;
    switch (d->horz_state) {
    case H_HDS: {
        d->bxr_latched = d->bxr;
        d->horz_state = H_HDW;
        d->horz_to_go = (d->hdr & 0x7F) + 1;
        static const int width_shift[4] = {5, 6, 7, 7};
        int width = width_shift[(d->mwr >> 4) & 3];
        uint16_t v = (uint16_t)(d->byr_latched & ((d->mwr & 0x40) ? 0x1FF : 0xFF));
        d->bat_row = v & 7;
        d->bat_address_mask = (1u << width) - 1;
        d->bat_address = ((uint32_t)(v >> 3) << width) | ((d->bxr_latched >> 3) & d->bat_address_mask);
        d->bat_column = d->bxr & 7;
        fetch_bat_tile_row(d);
        break;
    }
    case H_HDW: d->horz_state = H_HDE; d->horz_to_go = ((d->hdr >> 8) & 0x7F) + 1; break;
    case H_HDE: d->horz_state = H_HSW; d->horz_to_go = (d->hsr & 0x1F) + 1; break;
    default: {
        d->horz_state = H_HDS;
        int hds = (d->hsr >> 8) & 0x7F;
        d->horz_to_go = (hds > 2 ? hds : 2) + 1;
        while (d->vert_to_go == 0) next_vert_state(p);
        select_sprites(p);
        break;
    }
    }
    d->horz_steps = 0;
}

static uint16_t next_pixel(pce *p) {
    pce_vdc *d = &p->vdc;
    uint16_t data = PIX_SPRITE;
    if (d->vert_state == V_VDW && d->horz_state == H_HDW) {
        uint16_t sr = d->sprite_row[d->sprite_row_index & 1023];
        uint8_t sprite_data = (uint8_t)sr;
        int collision = (sr >> 15) & 1;
        if (d->cr & 0x80) {
            data = d->bat_tile_row[d->bat_column];
            if (sprite_data && (d->cr & 0x40)) {
                if (sr & 0x4000) data = (uint16_t)(PIX_SPRITE | sprite_data);
                else if (data == 0) data = (uint16_t)(PIX_SPRITE | sprite_data);
            }
        } else if (d->cr & 0x40) {
            data = (uint16_t)(PIX_SPRITE | sprite_data);
        }
        d->sprite_row_index++;
        if (++d->bat_column >= 8) {
            d->bat_address = (d->bat_address & ~d->bat_address_mask) | ((d->bat_address + 1) & d->bat_address_mask);
            d->bat_column = 0;
            fetch_bat_tile_row(d);
        }
        if (collision && (d->cr & 1)) { d->status |= ST_CR; vdc_irq(p, 1); }
    }
    if (++d->horz_steps == 8) {
        d->horz_to_go--;
        d->horz_steps = 0;
        while (d->horz_to_go == 0) next_horz_state(p);
    }
    return data;
}

static void handle_dma(pce *p) {
    pce_vdc *d = &p->vdc;
    if (!d->dma_enabled) return;
    int desr_inc = (d->dcr & 8) ? -1 : 1, sour_inc = (d->dcr & 4) ? -1 : 1;
    do {
        uint16_t v = d->sour <= 0x7FFF ? d->vram[d->sour] : 0;
        if (d->desr <= 0x7FFF) d->vram[d->desr] = v;
        d->sour = (uint16_t)(d->sour + sour_inc);
        d->desr = (uint16_t)(d->desr + desr_inc);
        d->lenr--;
    } while (d->lenr != 0xFFFF);
    if (d->dcr & 2) { d->status |= ST_DV; vdc_irq(p, 1); }
    d->dma_enabled = 0;
}

static void vsync_changed(pce *p, int state) {
    pce_vdc *d = &p->vdc;
    state &= 1;
    if (d->vsync != state) {
        if (!state) {
            d->vert_state = V_VCR;
            d->vert_to_go = 0;
            while (d->vert_to_go == 0) next_vert_state(p);
        } else {
            handle_vblank(p);
        }
    }
    d->vsync = state;
}

static void hsync_changed(pce *p, int state) {
    pce_vdc *d = &p->vdc;
    state &= 1;
    if (d->hsync != state) {
        if (state) {
            if (d->satb_countdown && --d->satb_countdown == 0) { d->status |= ST_DS; vdc_irq(p, 1); }
            d->horz_state = H_HSW;
            d->horz_to_go = 0;
            d->horz_steps = 0;
            d->byr_latched++;
            d->raster_count++;
            if (d->vert_to_go == 2 && d->vert_state == V_VDS) d->raster_count = 0x40;
            d->vert_to_go--;
            while (d->horz_to_go == 0) next_horz_state(p);
            handle_dma(p);
        } else if (d->raster_count == d->rcr && (d->cr & 4)) {
            d->status |= ST_RR;
            vdc_irq(p, 1);
        }
    }
    d->hsync = state;
}

static uint8_t vdc_read(pce *p, uint32_t off) {
    pce_vdc *d = &p->vdc;
    switch (off & 3) {
    case 0: {
        uint8_t v = d->status;
        d->status &= (uint8_t)~(ST_VD | ST_DV | ST_RR | ST_CR | ST_OR | ST_DS);
        vdc_irq(p, 0);
        return v;
    }
    case 2: return (uint8_t)d->vrr;
    case 3: {
        uint8_t v = (uint8_t)(d->vrr >> 8);
        if (d->reg_index == VxR) {
            d->marr = (uint16_t)(d->marr + vram_inc[(d->cr >> 11) & 3]);
            d->vrr = d->marr <= 0x7FFF ? d->vram[d->marr] : 0;
        }
        return v;
    }
    }
    return 0;
}

static void regs_w(pce *p, int reg, uint16_t data, uint16_t mask) {
    pce_vdc *d = &p->vdc;
#define COMBINE(x) ((x) = (uint16_t)(((x) & ~mask) | (data & mask)))
    switch (reg) {
    case MAWR: COMBINE(d->mawr); break;
    case MARR: COMBINE(d->marr); d->vrr = d->marr <= 0x7FFF ? d->vram[d->marr] : 0; break;
    case VxR:
        COMBINE(d->vwr);
        if (mask & 0xFF00) {
            if (d->mawr <= 0x7FFF) d->vram[d->mawr] = d->vwr;
            d->mawr = (uint16_t)(d->mawr + vram_inc[(d->cr >> 11) & 3]);
        }
        break;
    case CR: COMBINE(d->cr); break;
    case RCR: COMBINE(d->rcr); d->rcr &= 0x3FF; break;
    case BXR: COMBINE(d->bxr); d->bxr &= 0x3FF; break;
    case BYR: COMBINE(d->byr); d->byr &= 0x1FF; d->byr_latched = d->byr; break;
    case MWR: COMBINE(d->mwr); break;
    case HSR: COMBINE(d->hsr); break;
    case HDR: COMBINE(d->hdr); break;
    case VPR: COMBINE(d->vpr); break;
    case VDW: COMBINE(d->vdw); break;
    case VCR: COMBINE(d->vcr); break;
    case DCR: COMBINE(d->dcr); break;
    case SOUR: COMBINE(d->sour); break;
    case DESR: COMBINE(d->desr); break;
    case LENR: COMBINE(d->lenr); if (mask & 0xFF00) d->dma_enabled = 1; break;
    case DVSSR: COMBINE(d->dvssr); d->dvssr_written = 1; break;
    }
#undef COMBINE
}

static void vdc_write(pce *p, uint32_t off, uint8_t v) {
    switch (off & 3) {
    case 0: p->vdc.reg_index = v & 0x1F; break;
    case 2: regs_w(p, p->vdc.reg_index, v, 0x00FF); break;
    case 3: regs_w(p, p->vdc.reg_index, (uint16_t)(v << 8), 0xFF00); break;
    }
}

static void vdc_reset(pce_vdc *d) {
    memset(d, 0, sizeof *d);
    d->hsr = 0x0202;
    d->hdr = 0x041F;
    d->vpr = 0x0F02;
    d->vdw = 0x00EF;
    d->vcr = 0x0004;
    d->raster_count = 0x4000;
    d->vert_state = V_VSW;
    d->horz_state = H_HDS;
}

// ---------------------------------------------------------------------------
// HuC6260: one master clock at a time (after MAME's huc6260.cpp)

static void video_run(pce *p, unsigned long until) {
    while (p->video_clock < until) {
        if (p->pixel_clock == 0) p->pixel_data = next_pixel(p);
        int y = p->v - VIS_Y, x = p->h - VIS_X;
        if ((unsigned)y < PCE_H && x >= 0 && (x & 3) == 0 && (x >> 2) < PCE_W) p->frame[y * PCE_W + (x >> 2)] = p->palette[p->pixel_data & 0x1FF];
        p->pixel_clock = (p->pixel_clock + 1) % p->ppc;
        p->h = (p->h + 1) % WPF;
        if (p->h == HSYNC_START) {
            hsync_changed(p, 0);
        } else if (p->h == 0) {
            hsync_changed(p, 1);
            p->pixel_clock = 0;
            p->v = (p->v + 1) % p->vce_height;
        } else if (p->h == HSYNC_START + 30) {
            if (p->v >= p->vce_height - 4) vsync_changed(p, (p->v >= p->vce_height - 4 && p->v < p->vce_height - 1) ? 0 : 1);
        }
        p->video_clock++;
    }
}

static void video_catch_up(pce *p) { video_run(p, p->cpu.cyc * 3); }

static uint8_t vce_read(pce *p, uint32_t off) {
    switch (off & 7) {
    case 4: return (uint8_t)p->palette[p->vce_address];
    case 5: {
        uint8_t v = (uint8_t)(0xFE | (p->palette[p->vce_address] >> 8));
        p->vce_address = (p->vce_address + 1) & 0x1FF;
        return v;
    }
    }
    return 0xFF;
}

static void vce_write(pce *p, uint32_t off, uint8_t v) {
    switch (off & 7) {
    case 0:
        p->ppc = (v & 2) ? 2 : (v & 1) ? 3 : 4;
        p->vce_height = (v & 4) ? 262 : 263;
        break;
    case 2: p->vce_address = (uint16_t)((p->vce_address & 0x100) | v); break;
    case 3: p->vce_address = (uint16_t)((p->vce_address & 0xFF) | (v & 1) << 8); break;
    case 4: p->palette[p->vce_address] = (uint16_t)((p->palette[p->vce_address] & 0x100) | v); break;
    case 5:
        p->palette[p->vce_address] = (uint16_t)((p->palette[p->vce_address] & 0xFF) | (v & 1) << 8);
        p->vce_address = (p->vce_address + 1) & 0x1FF;
        break;
    }
}

// ---------------------------------------------------------------------------
// PSG (after MAME's c6280.cpp), averaged down to 48 kHz

static const uint8_t scale_tab[16] = {0x00, 0x03, 0x05, 0x07, 0x09, 0x0B, 0x0D, 0x0F, 0x10, 0x13, 0x15, 0x17, 0x19, 0x1B, 0x1D, 0x1F};

// Sum of one channel's output over n ticks (before volume).
static int32_t channel_ticks(pce *p, int c, int n) {
    pce_psg_channel *ch = &p->ch[c];
    int32_t acc = 0;
    if (c >= 4 && (ch->noise_control & 0x80)) {
        uint32_t step = (uint32_t)((ch->noise_control & 0x1F) ^ 0x1F);
        while (n > 0) {
            int run = ch->noise_counter > 0 ? (ch->noise_counter < n ? ch->noise_counter : n) : 1;
            int data = (ch->noise_seed & 1) ? 0x1F : 0;
            acc += (data - 16) * run;
            ch->noise_counter -= run;
            n -= run;
            if (ch->noise_counter <= 0) {
                ch->noise_counter = (int32_t)(step << 6);
                uint32_t s = ch->noise_seed;
                ch->noise_seed = (s >> 1) | (((s ^ (s >> 1) ^ (s >> 11) ^ (s >> 12) ^ (s >> 17)) & 1) << 17);
            }
        }
        return acc;
    }
    if (ch->control & 0x40) return (ch->dda - 16) * n;
    if ((p->lfo_control & 3) && c < 2) {
        if (c == 1) return (ch->waveform[ch->index] - 16) * n;
        pce_psg_channel *src = &p->ch[1];
        int lfo_step = src->frequency ? src->frequency : 0x1000;
        for (int i = 0; i < n; i++) {
            int32_t step = ch->frequency ? ch->frequency : 0x1000;
            if (p->lfo_control & 0x80) {
                src->tick = lfo_step * p->lfo_frequency;
                src->index = 0;
            } else {
                int lfo_data = src->waveform[src->index];
                if (--src->tick <= 0) { src->tick = lfo_step * p->lfo_frequency; src->index = (src->index + 1) & 0x1F; }
                step += (lfo_data - 16) << (((p->lfo_control & 3) - 1) << 1);
            }
            acc += ch->waveform[ch->index] - 16;
            if (--ch->tick <= 0) { ch->tick = step; ch->index = (ch->index + 1) & 0x1F; }
        }
        return acc;
    }
    int32_t step = ch->frequency ? ch->frequency : 0x1000;
    while (n > 0) {
        int run = ch->tick > 0 ? (ch->tick < n ? ch->tick : n) : 1;
        acc += (ch->waveform[ch->index] - 16) * run;
        ch->tick -= run;
        n -= run;
        if (ch->tick <= 0) { ch->tick = step; ch->index = (ch->index + 1) & 0x1F; }
    }
    return acc;
}

static void psg_catch_up(pce *p) {
    unsigned long now = p->cpu.cyc / 2;  // the PSG runs at half the CPU clock
    while (p->out_tick + PSG_HZ / PCE_AUDIO_RATE <= (double)now) {
        unsigned long end = (unsigned long)(p->out_tick + PSG_HZ / PCE_AUDIO_RATE);
        int n = (int)(end - p->psg_ticks);
        double mix = 0;
        if (n > 0) {
            int lmal = scale_tab[(p->psg_balance >> 4) & 15], rmal = scale_tab[p->psg_balance & 15];
            for (int c = 0; c < 6; c++) {
                if (!(p->psg_enabled & (1 << c))) continue;
                pce_psg_channel *ch = &p->ch[c];
                int lal = scale_tab[(ch->balance >> 4) & 15], ral = scale_tab[ch->balance & 15], al = ch->control & 0x1F;
                int vll = (0x1F - lmal) + (0x1F - al) + (0x1F - lal);
                int vlr = (0x1F - rmal) + (0x1F - al) + (0x1F - ral);
                if (vll > 0x1F) vll = 0x1F;
                if (vlr > 0x1F) vlr = 0x1F;
                int32_t sum = channel_ticks(p, c, n);
                mix += (double)sum * (p->volume_table[vll] + p->volume_table[vlr]) * 0.5;
            }
            mix /= n;
            p->psg_ticks = end;
        }
        float m = (float)(mix / 32768.0);
        float out = m - p->dc_in + 0.995f * p->dc_out;
        p->dc_in = m;
        p->dc_out = out;
        int v = (int)(out * 32767.0f);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        if (p->sample_count < PCE_MAX_SAMPLES) p->samples[p->sample_count++] = (int16_t)v;
        p->out_tick += PSG_HZ / PCE_AUDIO_RATE;
    }
}

static void psg_write(pce *p, uint32_t off, uint8_t v) {
    psg_catch_up(p);
    pce_psg_channel *ch = &p->ch[p->psg_select < 6 ? p->psg_select : 0];
    int sel = p->psg_select;
    switch (off & 0x0F) {
    case 0: p->psg_select = v & 7; break;
    case 1: p->psg_balance = v; break;
    case 2: if (sel < 6) ch->frequency = (uint16_t)((ch->frequency & 0x0F00) | v); break;
    case 3: if (sel < 6) ch->frequency = (uint16_t)((ch->frequency & 0x00FF) | ((v << 8) & 0x0F00)); break;
    case 4:
        if (sel >= 6) break;
        if ((ch->control & 0x40) && !(v & 0x40)) ch->index = 0;
        if (!(ch->control & 0x80) && (v & 0x80)) ch->tick = ch->frequency;
        ch->control = v;
        p->psg_enabled = (uint8_t)((p->psg_enabled & ~(1 << sel)) | ((v >> 7) & 1) << sel);
        break;
    case 5: if (sel < 6) ch->balance = v; break;
    case 6:
        if (sel >= 6) break;
        if (!(ch->control & 0x40)) {
            ch->waveform[ch->index & 0x1F] = v & 0x1F;
            if (!(ch->control & 0x80)) ch->index = (ch->index + 1) & 0x1F;
        } else {
            ch->dda = v & 0x1F;
        }
        break;
    case 7: if (sel < 6) ch->noise_control = v; break;
    case 8: p->lfo_frequency = v; break;
    case 9: p->lfo_control = v; break;
    }
}

// ---------------------------------------------------------------------------
// Memory map (physical 21-bit addresses through the CPU's page table)

static uint32_t timer_count(pce *p) {
    if (!p->timer_on) return p->timer_load;
    return p->timer_next > p->cpu.cyc ? (uint32_t)(p->timer_next - p->cpu.cyc) : 0;
}

static uint8_t io_read(void *u, uint32_t a) {
    pce *p = (pce *)u;
    if ((a >> 13) != 0xFF) return 0xFF;
    uint32_t off = a & 0x1FFF;
    switch (off >> 10) {
    case 0: return vdc_read(p, off);
    case 1: return vce_read(p, off);
    case 2: return p->io_buffer;
    case 3: return (uint8_t)(((timer_count(p) >> 10) & 0x7F) | (p->io_buffer & 0x80));
    case 4: {
        uint8_t nib = 0x0F;
        uint32_t in = p->inputs;
        if (!p->pad_clr) {
            if (p->pad_sel) {
                if (in & PCE_UP) nib &= ~1;
                if (in & PCE_RIGHT) nib &= ~2;
                if (in & PCE_DOWN) nib &= ~4;
                if (in & PCE_LEFT) nib &= ~8;
            } else {
                if (in & PCE_I) nib &= ~1;
                if (in & PCE_II) nib &= ~2;
                if (in & PCE_SELECT) nib &= ~4;
                if (in & PCE_RUN) nib &= ~8;
            }
        } else {
            nib = 0;
        }
        return (uint8_t)(nib | 0x70);  // Japanese PC Engine, no CD
    }
    case 5:
        switch (off & 3) {
        case 2: return (uint8_t)(p->cpu.irq_mask | (p->io_buffer & 0xF8));
        case 3: return (uint8_t)(p->cpu.irq_lines | (p->io_buffer & 0xF8));
        default: return p->io_buffer;
        }
    }
    return 0xFF;
}

static void io_write(void *u, uint32_t a, uint8_t v) {
    pce *p = (pce *)u;
    if ((a >> 13) != 0xFF) return;  // ROM
    uint32_t off = a & 0x1FFF;
    switch (off >> 10) {
    case 0: video_catch_up(p); vdc_write(p, off, v); break;
    case 1: video_catch_up(p); vce_write(p, off, v); break;
    case 2: p->io_buffer = v; psg_write(p, off, v); break;
    case 3:
        p->io_buffer = v;
        if (off & 1) {
            if ((v & 1) && !p->timer_on) p->timer_next = p->cpu.cyc + p->timer_load;
            p->timer_on = v & 1;
        } else {
            p->timer_load = ((uint32_t)(v & 0x7F) + 1) * 1024;
        }
        break;
    case 4:
        p->io_buffer = v;
        p->pad_sel = v & 1;
        p->pad_clr = (v >> 1) & 1;
        break;
    case 5:
        p->io_buffer = v;
        if ((off & 3) == 2) p->cpu.irq_mask = v & 7;
        else if ((off & 3) == 3) p->cpu.irq_lines &= (uint8_t)~H_TIMER;
        break;
    }
}

static void timer_update(pce *p) {
    if (!p->timer_on) return;
    while (p->cpu.cyc >= p->timer_next) {
        p->cpu.irq_lines |= H_TIMER;
        p->timer_next += p->timer_load;
    }
}

// ---------------------------------------------------------------------------
// Hooks for recompiled code

static void hook_fallback(h6280 *z) {
    pce *p = (pce *)z->userdata;
    p->interp_steps++;
    uint8_t page = z->mpr[z->pc >> 13];
    if (page < 0x80) {
        uint32_t k = (uint32_t)page << 16 | z->pc;
        p->missed[k >> 3] |= (uint8_t)(1 << (k & 7));
    }
    h6280_exec(z);  // interrupts were checked by the dispatcher
}
static int hook_bank(h6280 *z) { (void)z; return 0; }
static void hook_irq(h6280 *z) { h6280_take_irq(z); }

static int fetch_code(void *user, int page, uint16_t off) {
    pce *p = (pce *)user;
    if (page >= 0x80) return -1;
    return p->rom[(uint32_t)page << 13 | (off & 0x1FFF)];
}

// ---------------------------------------------------------------------------

pce *pce_create(const uint8_t *img, uint32_t size, const char **error) {
    if ((size & 0x1FFF) == 512) { img += 512; size -= 512; }
    if (size < 0x2000 || size > 0x100000 || (size & 0x1FFF)) { *error = "This doesn't look like a HuCard image"; return NULL; }
    pce *p = (pce *)calloc(1, sizeof *p);
    if (!p) { *error = "Out of memory"; return NULL; }
    p->rom = (uint8_t *)malloc(0x100000);
    p->missed = (uint8_t *)calloc(0x80 * 0x10000 / 8, 1);
    if (!p->rom || !p->missed) { pce_destroy(p); *error = "Out of memory"; return NULL; }
    // 128 KB blocks, mirrored the way HuCards decode (384 KB cards are special)
    int map[8];
    uint32_t blocks = (size + 0x1FFFF) / 0x20000;
    if (size == 0x60000) { int m[8] = {0, 1, 0, 1, 2, 2, 2, 2}; memcpy(map, m, sizeof map); }
    else if (size == 0x30000) { int m[8] = {0, 1, 2, 2, 0, 1, 2, 2}; memcpy(map, m, sizeof map); }
    else for (int i = 0; i < 8; i++) map[i] = (int)(i % blocks);
    for (int b = 0; b < 8; b++)
        for (uint32_t i = 0; i < 0x20000; i++) {
            uint32_t src = (uint32_t)map[b] * 0x20000 + i;
            p->rom[b * 0x20000 + i] = src < size ? img[src] : img[src % size];
        }
    p->rom_size = size;
    double level = 65535.0 / 6.0 / 32.0, step = 48.0 / 32.0;
    for (int i = 0; i < 31; i++) { p->volume_table[i] = (uint16_t)level; level /= pow(10.0, step / 20.0); }
    p->volume_table[31] = 0;
    return p;
}

void pce_destroy(pce *p) {
    if (!p) return;
    pg_native_free(&p->native);
    free(p->rom);
    free(p->missed);
    free(p);
}

void pce_reset(pce *p) {
    memset(p->ram, 0, sizeof p->ram);
    vdc_reset(&p->vdc);
    memset(p->palette, 0, sizeof p->palette);
    p->vce_address = 0;
    p->ppc = 4;
    p->vce_height = 263;
    p->pixel_clock = 0;
    p->pixel_data = 0;
    p->h = p->v = 0;
    p->video_clock = 0;
    p->frame_base = 0;
    p->io_buffer = 0;
    p->pad_sel = p->pad_clr = 0;
    p->timer_on = 0;
    p->timer_load = 128 * 1024;
    p->vdc_irq = 0;
    memset(p->ch, 0, sizeof p->ch);
    for (int c = 4; c < 6; c++) p->ch[c].noise_seed = 1;
    p->psg_select = p->psg_balance = p->psg_enabled = p->lfo_frequency = p->lfo_control = 0;
    p->psg_ticks = 0;
    p->out_tick = 0;
    p->dc_in = p->dc_out = 0;
    p->frames = 0;

    h6280 *z = &p->cpu;
    memset(z, 0, sizeof *z);
    for (int pg = 0; pg < 0x80; pg++) z->rmap[pg] = p->rom + (pg << 13);
    for (int pg = 0xF8; pg < 0xFC; pg++) z->rmap[pg] = z->wmap[pg] = p->ram;
    z->read = io_read;
    z->write = io_write;
    z->userdata = p;
    h6280_reset(z);
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

int pce_recompile(pce *p, const uint32_t *extra, int extra_count, int check_each_insn) {
    pg_native_free(&p->native);
    p->native_ok = 0;
    int n = extra_count > 0 ? extra_count : 0;
    uint32_t *entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(5 + n));
    if (!entries) { snprintf(p->status, sizeof p->status, "Out of memory"); return 0; }
    int en = 0;
    // reset and interrupt vectors, as seen with bank 0 at $E000
    for (int v = 0; v < 5; v++) {
        uint16_t va = (uint16_t)(0xFFF6 + v * 2);
        uint16_t t = (uint16_t)(p->rom[va & 0x1FFF] | p->rom[(va + 1) & 0x1FFF] << 8);
        if (t >= 0xE000) entries[en++] = t;
    }
    for (int i = 0; i < n; i++) entries[en++] = extra[i];
    pg_h6280_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.fetch = fetch_code;
    cfg.user = p;
    cfg.entries = entries;
    cfg.entry_count = en;
    cfg.check_every_instruction = check_each_insn;
    double t0 = now_ms();
    pg_recomp_result res;
    int rc = pg_h6280_recompile(&cfg, &res);
    free(entries);
    if (rc) { snprintf(p->status, sizeof p->status, "Recompiler failed; using the interpreter"); return 0; }
    double t1 = now_ms();
    pg_native_hooks hooks = {(void *)hook_fallback, (void *)hook_bank, (void *)hook_irq};
    rc = pg_native_build(&p->native, pg_h6280rt_text, pg_h6280_prelude, res.source, &hooks);
    double t2 = now_ms();
    p->translated = res.instructions;
    free(res.source);
    if (rc) { snprintf(p->status, sizeof p->status, "Native build failed, using the interpreter: %s", p->native.error); return 0; }
    p->native_ok = 1;
    snprintf(p->status, sizeof p->status, "Recompiled %d instructions (%.0f ms) and compiled them (%.0f ms)", res.instructions,
             t1 - t0, t2 - t1);
    return 1;
}

void pce_set_inputs(pce *p, uint32_t bits) {
    if ((bits & (PCE_LEFT | PCE_RIGHT)) == (PCE_LEFT | PCE_RIGHT)) bits &= ~(uint32_t)(PCE_LEFT | PCE_RIGHT);
    if ((bits & (PCE_UP | PCE_DOWN)) == (PCE_UP | PCE_DOWN)) bits &= ~(uint32_t)(PCE_UP | PCE_DOWN);
    p->inputs = bits;
}

static void run_cpu(pce *p, unsigned long until) {
    h6280 *z = &p->cpu;
    if (p->native_ok) {
        ((h6280_run_fn)p->native.run)(z, until);
    } else {
        while (z->cyc < until) {
            // as the native dispatcher: the slice can end right after an interrupt is taken
            if (h6280_irq_ready(z)) { h6280_take_irq(z); continue; }
            h6280_exec(z);
        }
    }
}

int pce_run_frame(pce *p, uint32_t *pixels, int16_t *audio) {
    p->sample_count = 0;
    // one frame of the colour encoder, in two slices a line (the second starts
    // at HSYNC, where raster interrupts fire)
    int lines = p->vce_height;
    for (int line = 0; line < lines; line++) {
        for (int part = 0; part < 2; part++) {
            unsigned long target = p->frame_base + (unsigned long)line * WPF + (part ? WPF : HSYNC_START);
            unsigned long cpu_until = (target + 2) / 3;
            timer_update(p);
            run_cpu(p, cpu_until);
            video_run(p, target);
            psg_catch_up(p);
        }
    }
    p->frame_base += (unsigned long)lines * WPF;
    p->frames++;
    for (int i = 0; i < PCE_W * PCE_H; i++) {
        uint16_t c = p->frame[i];
        int g = (c >> 6) & 7, r = (c >> 3) & 7, b = c & 7;
        pixels[i] = 0xFF000000u | (uint32_t)((r << 5) | (r << 2) | (r >> 1)) << 16 |
                    (uint32_t)((g << 5) | (g << 2) | (g >> 1)) << 8 | (uint32_t)((b << 5) | (b << 2) | (b >> 1));
    }
    memcpy(audio, p->samples, sizeof(int16_t) * (size_t)p->sample_count);
    return p->sample_count;
}

int pce_take_missed(pce *p, uint32_t *out, int max) {
    int c = 0;
    for (uint32_t k = 0; k < 0x80u << 16 && c < max; k++)
        if (p->missed[k >> 3] & (1 << (k & 7))) out[c++] = k;
    return c;
}

uint8_t pce_peek(pce *p, uint32_t a) { return p->ram[a & 0x1FFF]; }  // the 8 KB of work RAM (page $F8, zero page at $2000)
