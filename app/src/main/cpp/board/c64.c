// Commodore 64 board. See c64.h.
#define _POSIX_C_SOURCE 200809L
#include "c64.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../recomp/m6502recomp.h"
#include "../third_party/font8x8/font8x8_basic.h"

#define CYCLES_PER_LINE 63
#define LINES 312
#define CPU_HZ 985248.0
#define FIRST_LINE 15        // first raster line in the output picture
#define FIRST_X 32           // output x 0 = sprite x coordinate (24 - 32)

static const uint32_t palette[16] = {
    0xFF000000, 0xFFFFFFFF, 0xFF68372B, 0xFF70A4B2, 0xFF6F3D86, 0xFF588D43, 0xFF352879, 0xFFB8C76F,
    0xFF6F4F25, 0xFF433900, 0xFF9A6759, 0xFF444444, 0xFF6C6C6C, 0xFF9AD284, 0xFF6C5EB5, 0xFF959595,
};

// ---------------------------------------------------------------------------
// Interrupt lines

static void update_irq(c64 *c) {
    int vic = (c->irq_flags & c->vic[0x1A] & 0x0F) != 0;
    int cia = (c->cia[0].icr_data & 0x80) != 0;
    c->cpu.irq_line = (uint8_t)(vic || cia);
}

// ---------------------------------------------------------------------------
// 6526 CIA

static void cia_underflow_check(c64 *c, int n);

static void cia_set_icr(c64 *c, int n, uint8_t bits) {
    c64_cia *a = &c->cia[n];
    a->icr_data |= bits;
    if ((a->icr_data & a->icr_mask & 0x1F) && !(a->icr_data & 0x80)) {
        a->icr_data |= 0x80;
        if (n == 1) c->cpu.nmi_pending = 1;  // CIA 2 drives NMI (edge)
    }
    if (n == 0) update_irq(c);
}

// Runs a CIA's timers for some cycles.
static void cia_run(c64 *c, int n, unsigned long cycles) {
    c64_cia *a = &c->cia[n];
    int ta_under = 0;
    if (a->cra & 1) {
        unsigned long left = cycles;
        while (left) {
            if ((unsigned long)a->count[0] + 1 > left) { a->count[0] = (uint16_t)(a->count[0] - left); break; }
            left -= (unsigned long)a->count[0] + 1;
            ta_under++;
            a->count[0] = a->latch[0];
            cia_set_icr(c, n, 1);
            if (a->cra & 8) { a->cra &= (uint8_t)~1; break; }
            if (a->latch[0] == 0 && left > 0) { ta_under += (int)left; left = 0; }
        }
    }
    if (a->crb & 1) {
        unsigned long ticks = ((a->crb >> 5) & 3) == 2 ? (unsigned long)ta_under : ((a->crb >> 5) & 3) == 0 ? cycles : 0;
        while (ticks) {
            if ((unsigned long)a->count[1] + 1 > ticks) { a->count[1] = (uint16_t)(a->count[1] - ticks); break; }
            ticks -= (unsigned long)a->count[1] + 1;
            a->count[1] = a->latch[1];
            cia_set_icr(c, n, 2);
            if (a->crb & 8) { a->crb &= (uint8_t)~1; break; }
        }
    }
}

static void cia_sync(c64 *c) {
    unsigned long now = c->cpu.cyc;
    if (now > c->cia_synced) {
        cia_run(c, 0, now - c->cia_synced);
        cia_run(c, 1, now - c->cia_synced);
        c->cia_synced = now;
    }
}

// Keyboard matrix position of each key input: column (PA bit) * 8 + row (PB bit).
static const struct { uint32_t bit; int col, row; } keys[] = {
    {C64_SPACE, 7, 4}, {C64_RETURN, 0, 1}, {C64_F1, 0, 4}, {C64_F3, 0, 5}, {C64_F5, 0, 6}, {C64_F7, 0, 3},
    {C64_RUNSTOP, 7, 7}, {C64_KEY_Y, 3, 1}, {C64_KEY_N, 4, 7}, {C64_KEY_1, 7, 0}, {C64_KEY_2, 7, 3},
};

static uint8_t joy_bits(c64 *c) {
    uint32_t in = c->inputs;
    uint8_t j = 0;
    if (in & C64_UP) j |= 1;
    if (in & C64_DOWN) j |= 2;
    if (in & C64_LEFT) j |= 4;
    if (in & C64_RIGHT) j |= 8;
    if (in & C64_FIRE) j |= 16;
    return j;
}

static uint8_t cia_read(c64 *c, int n, int r) {
    c64_cia *a = &c->cia[n];
    cia_sync(c);
    switch (r) {
    case 0: {
        uint8_t v = (uint8_t)(a->pra | ~a->ddra);
        if (n == 0) {
            if (!(c->inputs & C64_JOY_PORT1)) v &= (uint8_t)~joy_bits(c);
        } else {
            v = (uint8_t)((v & 0x3F) | 0xC0);  // serial bus idle (no drive on the bus)
        }
        return v;
    }
    case 1: {
        uint8_t v = (uint8_t)(a->prb | ~a->ddrb);
        if (n == 0) {
            uint8_t cols = (uint8_t)~(a->pra | ~a->ddra);  // selected columns (driven low)
            for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++)
                if ((c->inputs & keys[i].bit) && (cols & (1 << keys[i].col))) v &= (uint8_t)~(1 << keys[i].row);
            if (c->inputs & C64_JOY_PORT1) v &= (uint8_t)~joy_bits(c);
        }
        return v;
    }
    case 2: return a->ddra;
    case 3: return a->ddrb;
    case 4: return (uint8_t)a->count[0];
    case 5: return (uint8_t)(a->count[0] >> 8);
    case 6: return (uint8_t)a->count[1];
    case 7: return (uint8_t)(a->count[1] >> 8);
    case 8: case 9: case 10: case 11: {
        if (r == 11) { memcpy(a->tod_latch, a->tod, 4); a->tod_latched = 1; }
        uint8_t v = a->tod_latched ? a->tod_latch[r - 8] : a->tod[r - 8];
        if (r == 8) a->tod_latched = 0;
        return v;
    }
    case 13: {
        uint8_t v = a->icr_data;
        a->icr_data = 0;
        if (n == 0) update_irq(c);
        return v;
    }
    case 14: return (uint8_t)(a->cra & ~0x10);
    case 15: return (uint8_t)(a->crb & ~0x10);
    }
    return 0;
}

static void cia_write(c64 *c, int n, int r, uint8_t v) {
    c64_cia *a = &c->cia[n];
    cia_sync(c);
    switch (r) {
    case 0: a->pra = v; break;
    case 1: a->prb = v; break;
    case 2: a->ddra = v; break;
    case 3: a->ddrb = v; break;
    case 4: a->latch[0] = (uint16_t)((a->latch[0] & 0xFF00) | v); break;
    case 5: a->latch[0] = (uint16_t)((a->latch[0] & 0xFF) | v << 8); if (!(a->cra & 1)) a->count[0] = a->latch[0]; break;
    case 6: a->latch[1] = (uint16_t)((a->latch[1] & 0xFF00) | v); break;
    case 7: a->latch[1] = (uint16_t)((a->latch[1] & 0xFF) | v << 8); if (!(a->crb & 1)) a->count[1] = a->latch[1]; break;
    case 8: case 9: case 10: case 11:
        if (a->crb & 0x80) a->tod_alarm[r - 8] = v;
        else { a->tod[r - 8] = v; a->tod_stopped = r == 11; if (r == 8) a->tod_stopped = 0; }
        break;
    case 13:
        if (v & 0x80) a->icr_mask |= v & 0x1F;
        else a->icr_mask &= (uint8_t)~(v & 0x1F);
        if ((a->icr_data & a->icr_mask & 0x1F) && !(a->icr_data & 0x80)) {
            a->icr_data |= 0x80;
            if (n == 1) c->cpu.nmi_pending = 1;
        }
        if (n == 0) update_irq(c);
        break;
    case 14:
        if (v & 0x10) a->count[0] = a->latch[0];
        a->cra = (uint8_t)(v & ~0x10);
        break;
    case 15:
        if (v & 0x10) a->count[1] = a->latch[1];
        a->crb = (uint8_t)(v & ~0x10);
        break;
    }
}

static uint8_t cia_read_raw_cra(c64 *c) { return c->cia[0].cra; }

static void tod_tick(c64 *c, int n) {  // one tenth of a second
    c64_cia *a = &c->cia[n];
    if (a->tod_stopped) return;
    uint8_t *t = a->tod;
    t[0] = (uint8_t)((t[0] + 1) & 0x0F);
    if (t[0] >= 10) {
        t[0] = 0;
        int s = (t[1] >> 4) * 10 + (t[1] & 15) + 1;
        if (s >= 60) {
            s = 0;
            int m = (t[2] >> 4) * 10 + (t[2] & 15) + 1;
            if (m >= 60) m = 0;
            t[2] = (uint8_t)((m / 10) << 4 | (m % 10));
        }
        t[1] = (uint8_t)((s / 10) << 4 | (s % 10));
    }
    if (!memcmp(a->tod, a->tod_alarm, 4)) cia_set_icr(c, n, 4);
}

// ---------------------------------------------------------------------------
// 6581 SID

static const uint32_t adsr_period[16] = {9, 32, 63, 95, 149, 220, 267, 313, 392, 977, 1954, 3126, 3907, 11720, 19532, 31251};

static int exp_div(int env) {
    if (env >= 93) return 1;
    if (env >= 54) return 2;
    if (env >= 26) return 4;
    if (env >= 14) return 8;
    if (env >= 6) return 16;
    return 30;
}

static void sid_write(c64 *c, int r, uint8_t v) {
    if (r >= 0x19) return;
    int vi = r / 7, vr = r % 7;
    if (r < 21) {
        c64_voice *w = &c->voice[vi];
        switch (vr) {
        case 0: w->freq = (uint16_t)((w->freq & 0xFF00) | v); break;
        case 1: w->freq = (uint16_t)((w->freq & 0xFF) | v << 8); break;
        case 2: w->pw = (uint16_t)((w->pw & 0xF00) | v); break;
        case 3: w->pw = (uint16_t)((w->pw & 0xFF) | (v & 15) << 8); break;
        case 4:
            if ((v & 1) && !(w->ctrl & 1)) { w->env_state = 0; w->rate_counter = 0; }
            if (!(v & 1) && (w->ctrl & 1)) { w->env_state = 2; w->rate_counter = 0; }
            if (v & 8) { w->acc = 0; w->shift = 0x7FFFF8; }
            w->ctrl = v;
            break;
        case 5: w->ad = v; break;
        case 6: w->sr = v; break;
        }
    }
    c->sid[r] = v;
}

static uint32_t noise_out(uint32_t s) {
    return ((s >> 22 & 1) << 7 | (s >> 20 & 1) << 6 | (s >> 16 & 1) << 5 | (s >> 13 & 1) << 4 | (s >> 11 & 1) << 3 |
            (s >> 7 & 1) << 2 | (s >> 4 & 1) << 1 | (s >> 2 & 1)) << 4;
}

static int voice_wave(c64 *c, int i) {
    c64_voice *w = &c->voice[i];
    c64_voice *src = &c->voice[(i + 2) % 3];
    int sel = w->ctrl >> 4;
    if (!sel) return 0x800;
    uint32_t out = 0xFFF;
    if (sel & 1) {
        uint32_t msb = w->acc & 0x800000;
        if (w->ctrl & 4) msb ^= src->acc & 0x800000;
        out &= ((msb ? ~w->acc : w->acc) >> 11) & 0xFFF;
    }
    if (sel & 2) out &= w->acc >> 12;
    if (sel & 4) out &= ((w->ctrl & 8) || (w->acc >> 12) >= w->pw) ? 0xFFF : 0;
    if (sel & 8) out &= noise_out(w->shift);
    return (int)out;
}

static void sid_clock(c64 *c, uint32_t n) {
    int msb_rose[3];
    for (int i = 0; i < 3; i++) {
        c64_voice *w = &c->voice[i];
        uint32_t old = w->acc;
        msb_rose[i] = 0;
        if (!(w->ctrl & 8)) {
            uint64_t na = (uint64_t)old + (uint64_t)w->freq * n;
            int edges = (int)(((na + 0x80000) >> 20) - (((uint64_t)old + 0x80000) >> 20));
            for (int e = 0; e < edges && e < 64; e++) {
                uint32_t s = w->shift;
                w->shift = ((s << 1) | (((s >> 22) ^ (s >> 17)) & 1)) & 0x7FFFFF;
            }
            msb_rose[i] = (na >> 23) != ((uint64_t)old >> 23) && ((na & 0x800000) != 0 || (na >> 24) != 0);
            w->acc = (uint32_t)na & 0xFFFFFF;
        }
        // envelope
        uint32_t period;
        if (w->env_state == 0) period = adsr_period[w->ad >> 4];
        else if (w->env_state == 1) period = adsr_period[w->ad & 15] * (uint32_t)exp_div(w->env);
        else period = adsr_period[w->sr & 15] * (uint32_t)exp_div(w->env);
        w->rate_counter += n;
        while (w->rate_counter >= period) {
            w->rate_counter -= period;
            if (w->env_state == 0) {
                if (++w->env >= 255) { w->env = 255; w->env_state = 1; }
            } else if (w->env_state == 1) {
                int sustain = (w->sr >> 4) * 17;
                if (w->env > sustain) w->env--;
            } else if (w->env > 0) {
                w->env--;
            }
            if (w->env_state == 0) period = adsr_period[w->ad >> 4];
            else if (w->env_state == 1) period = adsr_period[w->ad & 15] * (uint32_t)exp_div(w->env);
            else period = adsr_period[w->sr & 15] * (uint32_t)exp_div(w->env);
        }
    }
    for (int i = 0; i < 3; i++)  // hard sync from the previous voice
        if ((c->voice[i].ctrl & 2) && msb_rose[(i + 2) % 3]) c->voice[i].acc = 0;
}

static void sid_sample(c64 *c, uint32_t n) {
    sid_clock(c, n);
    float filt_in = 0, direct = 0;
    uint8_t route = c->sid[0x17], mode = c->sid[0x18];
    for (int i = 0; i < 3; i++) {
        float v = (float)(voice_wave(c, i) - 0x800) * (float)c->voice[i].env / (255.0f * 2048.0f);
        if (route & (1 << i)) filt_in += v;
        else if (!(i == 2 && (mode & 0x80))) direct += v;
    }
    int fc = (c->sid[0x15] & 7) | c->sid[0x16] << 3;
    float cutoff = 30.0f + (float)fc * 5.8f;
    float f = 2.0f * sinf(3.14159265f * cutoff / C64_AUDIO_RATE);
    if (f > 1.0f) f = 1.0f;
    float q = 1.0f / (0.707f + (float)(route >> 4) / 15.0f * 1.5f);
    float high = filt_in - c->flt_low - q * c->flt_band;
    c->flt_band += f * high;
    c->flt_low += f * c->flt_band;
    float fout = 0;
    if (mode & 0x10) fout += c->flt_low;
    if (mode & 0x20) fout += c->flt_band;
    if (mode & 0x40) fout += high;
    float mix = (direct + fout) * (float)(mode & 15) / 15.0f / 3.0f;
    float out = mix - c->dc_in + 0.995f * c->dc_out;
    c->dc_in = mix;
    c->dc_out = out;
    int s = (int)(out * 0.6f * 32767.0f);
    if (s > 32767) s = 32767;
    if (s < -32768) s = -32768;
    if (c->sample_count < C64_MAX_SAMPLES) c->samples[c->sample_count++] = (int16_t)s;
}

static void sid_catch_up(c64 *c) {
    double per = CPU_HZ / C64_AUDIO_RATE;
    while (c->sample_pos + per <= (double)c->cpu.cyc) {
        unsigned long end = (unsigned long)(c->sample_pos + per);
        uint32_t n = (uint32_t)(end - c->sid_clock);
        c->sid_clock = end;
        sid_sample(c, n);
        c->sample_pos += per;
    }
}

static uint8_t sid_read(c64 *c, int r) {
    switch (r) {
    case 0x19: case 0x1A: return 0xFF;
    case 0x1B: return (uint8_t)(voice_wave(c, 2) >> 4);
    case 0x1C: return (uint8_t)c->voice[2].env;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// VIC-II registers

static uint8_t vic_read(c64 *c, int r) {
    switch (r) {
    case 0x11: return (uint8_t)((c->vic[0x11] & 0x7F) | ((c->raster & 0x100) >> 1));
    case 0x12: return (uint8_t)c->raster;
    case 0x16: return (uint8_t)(c->vic[0x16] | 0xC0);
    case 0x18: return (uint8_t)(c->vic[0x18] | 0x01);
    case 0x19: return (uint8_t)(c->irq_flags | 0x70 | ((c->irq_flags & c->vic[0x1A] & 15) ? 0x80 : 0));
    case 0x1A: return (uint8_t)(c->vic[0x1A] | 0xF0);
    case 0x1E: case 0x1F: { uint8_t v = c->vic[r]; c->vic[r] = 0; return v; }
    }
    if (r >= 0x20 && r <= 0x2E) return (uint8_t)(c->vic[r] | 0xF0);
    if (r > 0x2E) return 0xFF;
    return c->vic[r];
}

static void vic_write(c64 *c, int r, uint8_t v) {
    switch (r) {
    case 0x11: c->vic[0x11] = v; c->raster_cmp = (uint16_t)((c->raster_cmp & 0xFF) | (v & 0x80) << 1); return;
    case 0x12: c->raster_cmp = (uint16_t)((c->raster_cmp & 0x100) | v); return;
    case 0x19: c->irq_flags &= (uint8_t)~(v & 15); update_irq(c); return;
    case 0x1A: c->vic[0x1A] = v & 15; update_irq(c); return;
    case 0x1E: case 0x1F: return;
    }
    if (r < 0x2F) c->vic[r] = v;
}

// ---------------------------------------------------------------------------
// 6510 memory map

static int cfg_bits(c64 *c) { return (c->port_data | ~c->port_dir) & 7; }

static uint8_t mem_read(void *u, uint16_t a) {
    c64 *c = (c64 *)u;
    if (a < 2) return a ? (uint8_t)((c->port_data & c->port_dir) | (~c->port_dir & 0x17)) : c->port_dir;
    int cfg = cfg_bits(c);
    switch (a >> 12) {
    case 0xA: case 0xB: return c->ram[a];  // no BASIC ROM: RAM shows through
    case 0xD:
        if (!(cfg & 3)) return c->ram[a];
        if (!(cfg & 4)) return c->chargen[a & 0xFFF];
        if (a < 0xD400) return vic_read(c, a & 0x3F);
        if (a < 0xD800) return sid_read(c, a & 0x1F);
        if (a < 0xDC00) return (uint8_t)(c->color[a & 0x3FF] | 0xF0);
        if (a < 0xDD00) return cia_read(c, 0, a & 15);
        if (a < 0xDE00) return cia_read(c, 1, a & 15);
        return 0xFF;
    case 0xE: case 0xF:
        return (cfg & 2) ? c->kernal[a & 0x1FFF] : c->ram[a];
    }
    return c->ram[a];
}

static void ram_write(c64 *c, uint16_t a, uint8_t v) {
    if (c->ram[a] == v) return;
    c->ram[a] = v;
    int p = a >> 8;
    uint16_t o = c->page_owner[p];
    if (o) {
        // only a change to the code itself makes the page stop matching
        struct c64_snap *sn = &c->snaps[o - 1];
        int b = a & 0xFF, bit = 1 << (b & 7), k = b >> 3;
        if ((sn->mask[k] & bit) && !(sn->cvmask[k] & bit)) {
            if (!(sn->opmask[k] & bit)) {
                // a rewritten operand: from now on it is read when the code runs
                sn->vmask[k] |= (uint8_t)bit;
                if (!sn->compiled) { sn->cvmask[k] |= (uint8_t)bit; return; }
            }
            c->page_owner[p] = 0;
            c->page_checked[p] = 0;
        }
    } else {
        c->page_checked[p] = 0;
    }
}

static void mem_write(void *u, uint16_t a, uint8_t v) {
    c64 *c = (c64 *)u;
    if (a < 2) {
        if (a) c->port_data = v; else c->port_dir = v;
        c->ram[a] = v;
        return;
    }
    if ((a >> 12) == 0xD && (cfg_bits(c) & 3) && (cfg_bits(c) & 4)) {
        if (a < 0xD400) vic_write(c, a & 0x3F, v);
        else if (a < 0xD800) { sid_catch_up(c); sid_write(c, a & 0x1F, v); }
        else if (a < 0xDC00) c->color[a & 0x3FF] = v & 15;
        else if (a < 0xDD00) cia_write(c, 0, a & 15, v);
        else if (a < 0xDE00) cia_write(c, 1, a & 15, v);
        return;
    }
    ram_write(c, a, v);
}

// VIC's view: 16 KB bank from CIA 2, character ROM at $1000-$1FFF of banks 0 and 2.
static uint8_t vic_fetch(c64 *c, uint16_t a14) {
    c64_cia *b = &c->cia[1];
    int bank = 3 - ((b->pra | ~b->ddra) & 3);
    a14 &= 0x3FFF;
    if ((bank == 0 || bank == 2) && (a14 & 0x3000) == 0x1000) return c->chargen[a14 & 0xFFF];
    return c->ram[(bank << 14) | a14];
}

// ---------------------------------------------------------------------------
// Video: one raster line at a time

static void render_line(c64 *c, int line) {
    int y = line - FIRST_LINE;
    if (y < 0 || y >= C64_H) return;
    uint8_t *out = c->frame + y * C64_W;
    uint8_t *v = c->vic;
    uint8_t border = v[0x20] & 15;
    int den = (v[0x11] & 0x10) != 0;
    int rsel = v[0x11] & 8, csel = v[0x16] & 8;
    int top = rsel ? 51 : 55, bottom = rsel ? 251 : 247;
    int left = csel ? 24 : 31, right = csel ? 344 : 335;
    // background and foreground mask for sprite priority
    uint8_t fg[C64_W];
    memset(fg, 0, sizeof fg);
    if (line < top || line >= bottom || !den) {
        memset(out, border, C64_W);
    } else {
        int ecm = v[0x11] & 0x40, bmm = v[0x11] & 0x20, mcm = v[0x16] & 0x10;
        int xs = v[0x16] & 7, ys = v[0x11] & 7;
        int rel = line - 0x30 - ys;
        int row = rel >> 3, py = rel & 7;
        uint16_t screen = (uint16_t)((v[0x18] >> 4) << 10);
        uint16_t chars = (uint16_t)(((v[0x18] >> 1) & 7) << 11);
        uint16_t bitmap = (uint16_t)((v[0x18] & 8) << 10);
        uint8_t bg0 = v[0x21] & 15;
        for (int x = 0; x < C64_W; x++) {
            int sx = x + 24 - FIRST_X;      // sprite coordinate
            int px = sx - 24 - xs;           // pixel in the 320-wide display
            if (sx < left || sx >= right) { out[x] = border; continue; }
            if (rel < 0 || row > 24 || px < 0) { out[x] = bg0; continue; }
            int col = px >> 3, bit = 7 - (px & 7);
            if (col > 39) { out[x] = bg0; continue; }
            int cell = row * 40 + col;
            uint8_t sc = vic_fetch(c, (uint16_t)(screen + cell));
            uint8_t cr = c->color[cell] & 15;
            uint8_t pix = bg0, front = 0;
            if (!bmm) {
                uint8_t code = ecm ? (sc & 0x3F) : sc;
                uint8_t g = vic_fetch(c, (uint16_t)(chars + code * 8 + py));
                if (ecm && mcm) { pix = 0; }
                else if (mcm && (cr & 8)) {
                    int pair = (g >> (bit & ~1)) & 3;
                    pix = pair == 0 ? bg0 : pair == 1 ? (v[0x22] & 15) : pair == 2 ? (v[0x23] & 15) : (cr & 7);
                    front = pair >= 2;
                } else if (ecm) {
                    pix = (g >> bit) & 1 ? cr : (v[0x21 + (sc >> 6)] & 15);
                    front = (g >> bit) & 1;
                } else {
                    pix = (g >> bit) & 1 ? cr : bg0;
                    front = (g >> bit) & 1;
                }
            } else {
                uint8_t g = vic_fetch(c, (uint16_t)(bitmap + cell * 8 + py));
                if (ecm) pix = 0;
                else if (mcm) {
                    int pair = (g >> (bit & ~1)) & 3;
                    pix = pair == 0 ? bg0 : pair == 1 ? (sc >> 4) : pair == 2 ? (sc & 15) : cr;
                    front = pair >= 2;
                } else {
                    pix = (g >> bit) & 1 ? (sc >> 4) : (sc & 15);
                    front = (g >> bit) & 1;
                }
            }
            out[x] = pix;
            fg[x] = front;
        }
    }
    // sprites: 7 first, so lower numbers end up on top
    uint8_t spr_pix[C64_W];
    int8_t spr_who[C64_W];
    memset(spr_who, -1, sizeof spr_who);
    uint16_t sprptr_base = (uint16_t)(((v[0x18] >> 4) << 10) + 0x3F8);
    uint8_t coll_ss = 0, coll_sb = 0;
    for (int s = 7; s >= 0; s--) {
        if (!(v[0x15] & (1 << s))) continue;
        int sy = v[1 + s * 2];
        int yexp = (v[0x17] >> s) & 1, xexp = (v[0x1D] >> s) & 1;
        int dy = line - sy, h = yexp ? 42 : 21;
        if (dy < 0 || dy >= h) continue;
        int srow = yexp ? dy >> 1 : dy;
        uint16_t data = (uint16_t)(vic_fetch(c, (uint16_t)(sprptr_base + s)) * 64 + srow * 3);
        uint32_t bits = (uint32_t)vic_fetch(c, data) << 16 | (uint32_t)vic_fetch(c, (uint16_t)(data + 1)) << 8 | vic_fetch(c, (uint16_t)(data + 2));
        int sx0 = v[s * 2] | ((v[0x10] >> s) & 1) << 8;
        int mc = (v[0x1C] >> s) & 1, behind = (v[0x1B] >> s) & 1;
        int width = xexp ? 48 : 24;
        for (int i = 0; i < width; i++) {
            int bx = xexp ? i >> 1 : i;
            int col;
            if (mc) {
                int pair = (bits >> (22 - (bx & ~1))) & 3;
                if (!pair) continue;
                col = pair == 1 ? (v[0x25] & 15) : pair == 2 ? (v[0x27 + s] & 15) : (v[0x26] & 15);
            } else {
                if (!((bits >> (23 - bx)) & 1)) continue;
                col = v[0x27 + s] & 15;
            }
            int x = sx0 + i - 24 + FIRST_X;
            if (sx0 + i >= 0x1F8) x -= 0x1F8;  // x wraps at 504
            if (x < 0 || x >= C64_W) continue;
            if (spr_who[x] >= 0) coll_ss |= (uint8_t)((1 << s) | (1 << spr_who[x]));
            if (fg[x]) coll_sb |= (uint8_t)(1 << s);
            spr_pix[x] = (uint8_t)(col | (behind ? 0x80 : 0));
            spr_who[x] = (int8_t)s;
        }
    }
    int sxl = (csel ? 24 : 31) - 24 + FIRST_X, sxr = (csel ? 344 : 335) - 24 + FIRST_X;
    int vis = line >= top && line < bottom && den;
    for (int x = 0; x < C64_W; x++) {
        if (spr_who[x] < 0) continue;
        if (!vis || x < sxl || x >= sxr) continue;  // the border covers sprites
        if ((spr_pix[x] & 0x80) && fg[x]) continue;
        out[x] = spr_pix[x] & 15;
    }
    if (coll_ss) {
        if (!c->vic[0x1E]) { c->irq_flags |= 4; update_irq(c); }
        c->vic[0x1E] |= coll_ss;
    }
    if (coll_sb) {
        if (!c->vic[0x1F]) { c->irq_flags |= 2; update_irq(c); }
        c->vic[0x1F] |= coll_sb;
    }
}

// ---------------------------------------------------------------------------
// The host's stand-in for the KERNAL: real code for the interrupt entry and
// exit paths, traps for the routines games call.

static const struct { uint16_t at; uint8_t code[24]; int n; } stub_code[] = {
    {0xFF48, {0x48, 0x8A, 0x48, 0x98, 0x48, 0xBA, 0xBD, 0x04, 0x01, 0x29, 0x10, 0xF0, 0x03, 0x6C, 0x16, 0x03, 0x6C, 0x14, 0x03}, 19},
    {0xEA7E, {0xAD, 0x0D, 0xDC, 0x68, 0xA8, 0x68, 0xAA, 0x68, 0x40}, 9},
    {0xFE43, {0x78, 0x6C, 0x18, 0x03}, 4},
    {0xFE47, {0x48, 0x8A, 0x48, 0x98, 0x48, 0xAD, 0x0D, 0xDD, 0x4C, 0xBC, 0xFE}, 11},
    {0xFEBC, {0x68, 0xA8, 0x68, 0xAA, 0x68, 0x40}, 6},
    {0xFE66, {0x68, 0xA8, 0x68, 0xAA, 0x68, 0x40}, 6},
};

static void build_kernal(c64 *c) {
    memset(c->kernal, 0, sizeof c->kernal);
    for (unsigned i = 0; i < sizeof stub_code / sizeof stub_code[0]; i++)
        memcpy(c->kernal + (stub_code[i].at - 0xE000), stub_code[i].code, (size_t)stub_code[i].n);
    uint8_t *k = c->kernal;
    k[0x1FFA] = 0x43; k[0x1FFB] = 0xFE;  // NMI
    k[0x1FFC] = 0xE2; k[0x1FFD] = 0xFC;  // reset
    k[0x1FFE] = 0x48; k[0x1FFF] = 0xFF;  // IRQ
}

static void build_chargen(c64 *c) {
    // screen codes -> ASCII for the two character sets, from a public-domain font
    for (int set = 0; set < 2; set++)
        for (int code = 0; code < 128; code++) {
            int ch;
            if (code == 0) ch = '@';
            else if (code < 27) ch = set ? 'a' + code - 1 : 'A' + code - 1;
            else if (code < 32) ch = "[$]^<"[code - 27];
            else if (code < 64) ch = code;
            else if (set && code >= 65 && code < 91) ch = 'A' + code - 65;
            else ch = code == 64 || code == 96 ? '-' : ' ';
            const unsigned char *g = (const unsigned char *)font8x8_basic[ch & 0x7F];
            for (int r = 0; r < 8; r++) {
                uint8_t b = 0;
                for (int i = 0; i < 8; i++) if (g[r] & (1 << i)) b |= (uint8_t)(0x80 >> i);
                c->chargen[set * 0x800 + code * 8 + r] = b;
                c->chargen[set * 0x800 + (code + 128) * 8 + r] = (uint8_t)~b;
            }
        }
}

static int name_matches(const char *pat, int plen, const char *name) {
    int n = (int)strlen(name);
    for (int i = 0; i < plen; i++) {
        if (pat[i] == '*') return 1;
        if (i >= n) return 0;
        if (pat[i] != '?' && pat[i] != name[i]) return 0;
    }
    return plen == n;
}

static int find_file(c64 *c, const char *pat, int plen) {
    // drive syntax: "0:NAME", leading "@" etc.
    if (plen >= 2 && pat[1] == ':') { pat += 2; plen -= 2; }
    if (plen == 1 && pat[0] == '$') return -1;
    for (int i = 0; i < c->file_count; i++)
        if (name_matches(pat, plen, c->files[i].name)) return i;
    return -1;
}

// Loads file i at its own address (or at `to`). Returns the end address.
static uint16_t load_file(c64 *c, int i, int relocate, uint16_t to) {
    c64_file *f = &c->files[i];
    uint16_t at = relocate ? to : f->load;
    for (uint32_t k = 0; k < f->size && at + k < 0x10000; k++) ram_write(c, (uint16_t)(at + k), f->data[k]);
    return (uint16_t)(at + f->size);
}

static uint8_t serial_byte(c64 *c) {
    if (c->serial_file < 0) { c->ram[0x90] = 0x42; return 0x0D; }
    c64_file *f = &c->files[c->serial_file];
    uint32_t total = f->size + 2;
    uint8_t v = c->serial_pos == 0 ? (uint8_t)f->load : c->serial_pos == 1 ? (uint8_t)(f->load >> 8) : f->data[c->serial_pos - 2];
    c->serial_pos++;
    c->ram[0x90] = 0;
    if (c->serial_pos >= total) {
        c->ram[0x90] = 0x40;  // EOI
        c->serial_file = -1;
    }
    return v;
}

static void rts(c64 *c) { c->cpu.pc = (uint16_t)(pop16(&c->cpu) + 1); }

static void set_carry(c64 *c, int on) { c->cpu.p = (uint8_t)((c->cpu.p & ~FC) | (on ? FC : 0)); }

static void clear_screen(c64 *c) {
    uint16_t scr = (uint16_t)(c->ram[0x288] << 8);
    for (int i = 0; i < 1000; i++) {
        ram_write(c, (uint16_t)(scr + i), 0x20);
        c->color[i] = c->ram[0x286] & 15;
    }
    c->ram[0xD3] = c->ram[0xD6] = 0;
}

static void chrout(c64 *c, uint8_t ch) {
    uint16_t scr = (uint16_t)(c->ram[0x288] << 8);
    int col = c->ram[0xD3], row = c->ram[0xD6];
    if (ch == 13) { col = 0; row++; }
    else if (ch == 147) { clear_screen(c); return; }
    else if (ch == 19) { col = row = 0; }
    else if (ch >= 32 && ch < 128) {
        uint8_t sc = ch >= 64 && ch < 96 ? (uint8_t)(ch - 64) : ch >= 96 ? (uint8_t)(ch - 32) : ch;
        if (row < 25 && col < 40) {
            ram_write(c, (uint16_t)(scr + row * 40 + col), sc);
            c->color[row * 40 + col] = c->ram[0x286] & 15;
        }
        if (++col >= 40) { col = 0; row++; }
    }
    if (row > 24) row = 24;
    c->ram[0xD3] = (uint8_t)col;
    c->ram[0xD6] = (uint8_t)row;
}

static void set_vectors(c64 *c) {
    static const uint16_t vec[16] = {0xEA31, 0xFE66, 0xFE47, 0xF34A, 0xF291, 0xF20E, 0xF250, 0xF333,
                                     0xF157, 0xF1CA, 0xF6ED, 0xF13E, 0xF32F, 0xFE66, 0xF4A5, 0xF5ED};
    for (int i = 0; i < 16; i++) { c->ram[0x314 + i * 2] = (uint8_t)vec[i]; c->ram[0x315 + i * 2] = (uint8_t)(vec[i] >> 8); }
}

static void start_jiffy_timer(c64 *c) {  // $FDDD: 60 Hz interrupts from CIA 1 timer A
    cia_write(c, 0, 4, 0x25);
    cia_write(c, 0, 5, 0x40);
    cia_write(c, 0, 13, 0x81);
    cia_write(c, 0, 14, (uint8_t)((cia_read_raw_cra(c) & 0x80) | 0x11));
}

static void ioinit(c64 *c) {
    cia_write(c, 0, 13, 0x7F); cia_write(c, 1, 13, 0x7F);
    cia_write(c, 0, 0, 0x7F);
    cia_write(c, 0, 14, 0x08); cia_write(c, 1, 14, 0x08); cia_write(c, 0, 15, 0x08); cia_write(c, 1, 15, 0x08);
    cia_write(c, 0, 3, 0); cia_write(c, 1, 3, 0);
    sid_write(c, 0x18, 0);
    cia_write(c, 0, 2, 0xFF);
    cia_write(c, 1, 0, 0x07); cia_write(c, 1, 2, 0x3F);
    c->port_data = 0xE7; c->port_dir = 0x2F;
    start_jiffy_timer(c);
}

static void cint(c64 *c) {
    static const uint8_t vic_init[0x2F] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x1B, 0, 0, 0, 0, 0x08, 0,
                                          0x14, 0x0F, 0, 0, 0, 0, 0, 0, 14, 6, 1, 2, 3, 4, 0, 1, 2, 3, 4, 5, 6, 7};
    for (int r = 0; r < 0x2F; r++) vic_write(c, r, vic_init[r]);
    c->ram[0x288] = 0x04;
    c->ram[0x286] = 14;
    clear_screen(c);
    start_jiffy_timer(c);
}

// Runs a KERNAL routine at z->pc if it is one the host provides. Returns 1 if handled.
static int kernal_trap(c64 *c) {
    m6502 *z = &c->cpu;
    uint16_t pc = z->pc;
    if (pc < 0xE000 || !(cfg_bits(c) & 2)) return 0;
    for (unsigned i = 0; i < sizeof stub_code / sizeof stub_code[0]; i++)
        if (pc >= stub_code[i].at && pc < stub_code[i].at + stub_code[i].n) return 0;  // real code
    switch (pc) {
    case 0xEA31:  // standard IRQ: jiffy clock, then exit
        if (!++c->ram[0xA2] && !++c->ram[0xA1]) c->ram[0xA0]++;
        z->pc = 0xEA7E;
        return 1;
    case 0xFFBA: c->ram[0xB8] = z->a; c->ram[0xBA] = z->x; c->ram[0xB9] = z->y; break;      // SETLFS
    case 0xFFBD: c->ram[0xB7] = z->a; c->ram[0xBB] = z->x; c->ram[0xBC] = z->y; break;      // SETNAM
    case 0xFFD5: case 0xF49E: {                                                              // LOAD
        char name[32];
        int len = c->ram[0xB7];
        if (len > 31) len = 31;
        uint16_t na = (uint16_t)(c->ram[0xBB] | c->ram[0xBC] << 8);
        for (int i = 0; i < len; i++) name[i] = (char)mem_read(c, (uint16_t)(na + i));
        name[len] = 0;
        int f = find_file(c, name, len);
        if (f < 0) { z->a = 4; set_carry(c, 1); break; }
        int relocate = c->ram[0xB9] == 0;
        uint16_t end = load_file(c, f, relocate, (uint16_t)(z->x | z->y << 8));
        c->ram[0xAE] = (uint8_t)end; c->ram[0xAF] = (uint8_t)(end >> 8);
        z->x = (uint8_t)end; z->y = (uint8_t)(end >> 8);
        z->a = 0;
        c->ram[0x90] = 0x40;
        set_carry(c, 0);
        break;
    }
    case 0xF3D5: case 0xFFC0: {                                                              // open a file (serial)
        char name[32];
        int len = c->ram[0xB7];
        if (len > 31) len = 31;
        uint16_t na = (uint16_t)(c->ram[0xBB] | c->ram[0xBC] << 8);
        for (int i = 0; i < len; i++) name[i] = (char)mem_read(c, (uint16_t)(na + i));
        c->serial_file = len ? find_file(c, name, len) : -1;
        c->serial_pos = 0;
        c->ram[0x90] = c->serial_file < 0 && len ? 0x80 : 0;  // device present, file missing
        set_carry(c, 0);
        break;
    }
    case 0xEE13: case 0xFFA5: z->a = serial_byte(c); set_carry(c, 0); break;               // ACPTR
    case 0xFFCF: z->a = c->serial_file >= 0 ? serial_byte(c) : 0x0D; set_carry(c, 0); break; // CHRIN
    case 0xFFE4: z->a = 0; set_carry(c, 0); break;                                           // GETIN
    case 0xED09: case 0xED0C: case 0xEDB9: case 0xEDC7: case 0xEDEF: case 0xEDFE: case 0xEDDD: // serial bus
    case 0xFFB4: case 0xFF96: case 0xFFAB: case 0xFFAE: case 0xFFB1: case 0xFF93: case 0xFFA8:
    case 0xF642: case 0xF291: case 0xF633: case 0xF646:
        if (pc == 0xEDDD || pc == 0xFFA8) set_carry(c, 0);
        c->ram[0x90] &= 0x40;
        break;
    case 0xFFD2: chrout(c, z->a); set_carry(c, 0); break;                                   // CHROUT
    case 0xE544: case 0xE55F: clear_screen(c); break;
    case 0xE566: c->ram[0xD3] = c->ram[0xD6] = 0; break;
    case 0xFFF0: if (z->p & FC) { z->x = c->ram[0xD6]; z->y = c->ram[0xD3]; } else { c->ram[0xD6] = z->x; c->ram[0xD3] = z->y; } break;  // PLOT
    case 0xFF8A: case 0xFD15: set_vectors(c); break;                                       // RESTOR
    case 0xFFE1: z->p &= (uint8_t)~FZ; break;                                               // STOP: not pressed
    case 0xFFDE: z->a = c->ram[0xA2]; z->x = c->ram[0xA1]; z->y = c->ram[0xA0]; break;      // RDTIM
    case 0xFFDB: c->ram[0xA2] = z->a; c->ram[0xA1] = z->x; c->ram[0xA0] = z->y; break;      // SETTIM
    case 0xFFEA: if (!++c->ram[0xA2] && !++c->ram[0xA1]) c->ram[0xA0]++; break;             // UDTIM
    case 0xFF84: case 0xFDA3: ioinit(c); break;                                             // IOINIT
    case 0xFF81: case 0xFF5B: cint(c); break;                                               // CINT
    case 0xFF9F: case 0xFFCC: case 0xFFE7: case 0xFFC3: case 0xFF87:  // SCNKEY CLRCHN CLALL CLOSE RAMTAS
        set_carry(c, 0);
        break;
    case 0xFFC6: case 0xFFC9: set_carry(c, 0); break;                                         // CHKIN CHKOUT
    case 0xFFB7: z->a = c->ram[0x90]; break;                                                 // READST
    case 0xFF90: c->ram[0x9D] = z->a; break;                                                 // SETMSG
    case 0xFCE2:                                                                             // reset: stop here
        snprintf(c->error, sizeof c->error, "The game reset the computer");
        c->halted = 1;
        return 1;
    default:
        snprintf(c->error, sizeof c->error, "The game called a KERNAL routine the host doesn't provide ($%04X)", pc);
        c->halted = 1;
        return 1;
    }
    rts(c);
    return 1;
}

// One instruction (or interrupt entry) on the interpreter.
static void interp_step(c64 *c) {
    m6502 *z = &c->cpu;
    if (z->nmi_pending || (z->irq_line && !(z->p & FI))) { m6502_take_interrupts(z); return; }
    if (kernal_trap(c)) { z->cyc += 6; return; }
    if (z->jammed) { z->cyc += 2; return; }
    m6502_exec(z, nextb(z));
}

// ---------------------------------------------------------------------------
// Code pages and hooks for recompiled code

static uint32_t page_hash(const uint8_t *d, int page) {
    uint32_t h = 2166136261u ^ (uint32_t)page;
    for (int i = 0; i < 256; i++) h = (h ^ d[i]) * 16777619u;
    return h;
}

static int code_page(c64 *c, uint16_t pc) {
    // RAM pages only, outside the zero page and stack, and not under visible ROM or I/O
    int cfg = cfg_bits(c);
    if (pc < 0x200) return 0;
    if (pc >= 0xE000 && (cfg & 2)) return 0;
    if (pc >= 0xD000 && pc < 0xE000 && (cfg & 3)) return 0;
    return 1;
}

static struct c64_snap *add_snap(c64 *c, int page, const uint8_t *data) {
    if (c->snap_count == c->snap_cap) {
        int cap = c->snap_cap ? c->snap_cap * 2 : 64;
        struct c64_snap *n = (struct c64_snap *)realloc(c->snaps, sizeof *n * (size_t)cap);
        if (!n) return NULL;
        c->snaps = n;
        c->snap_cap = cap;
    }
    struct c64_snap *sn = &c->snaps[c->snap_count++];
    memset(sn, 0, sizeof *sn);
    sn->page = (uint8_t)page;
    memcpy(sn->data, data, 256);
    sn->hash = page_hash(data, page);
    sn->id = (uint16_t)((sn->hash ^ (sn->hash >> 13) ^ (sn->hash >> 26)) & 0x1FFF);
    return sn;
}

static int snap_matches(const struct c64_snap *sn, const uint8_t *page) {
    for (int k = 0; k < 32; k++) {
        uint8_t m = (uint8_t)(sn->mask[k] & ~sn->cvmask[k]);
        if (!m) continue;
        for (int b = 0; b < 8; b++)
            if (((m >> b) & 1) && sn->data[k * 8 + b] != page[k * 8 + b]) return 0;
    }
    return 1;
}

// Finds the snapshot whose code matches a page's current content.
static void identify_page(c64 *c, int p) {
    if (c->page_checked[p]) return;
    c->page_checked[p] = 1;
    const uint8_t *cur = c->ram + (p << 8);
    for (int i = 0; i < c->snap_count; i++)
        if (c->snaps[i].page == p && snap_matches(&c->snaps[i], cur)) {
            c->page_owner[p] = (uint16_t)(i + 1);
            return;
        }
}

static const uint8_t oplen[256] = {
    2, 2, 1, 2, 2, 2, 2, 2, 1, 2, 1, 2, 3, 3, 3, 3, 2, 2, 1, 2, 2, 2, 2, 2, 1, 3, 1, 3, 3, 3, 3, 3,
    3, 2, 1, 2, 2, 2, 2, 2, 1, 2, 1, 2, 3, 3, 3, 3, 2, 2, 1, 2, 2, 2, 2, 2, 1, 3, 1, 3, 3, 3, 3, 3,
    1, 2, 1, 2, 2, 2, 2, 2, 1, 2, 1, 2, 3, 3, 3, 3, 2, 2, 1, 2, 2, 2, 2, 2, 1, 3, 1, 3, 3, 3, 3, 3,
    1, 2, 1, 2, 2, 2, 2, 2, 1, 2, 1, 2, 3, 3, 3, 3, 2, 2, 1, 2, 2, 2, 2, 2, 1, 3, 1, 3, 3, 3, 3, 3,
    2, 2, 2, 2, 2, 2, 2, 2, 1, 2, 1, 2, 3, 3, 3, 3, 2, 2, 1, 2, 2, 2, 2, 2, 1, 3, 1, 3, 3, 3, 3, 3,
    2, 2, 2, 2, 2, 2, 2, 2, 1, 2, 1, 2, 3, 3, 3, 3, 2, 2, 1, 2, 2, 2, 2, 2, 1, 3, 1, 3, 3, 3, 3, 3,
    2, 2, 2, 2, 2, 2, 2, 2, 1, 2, 1, 2, 3, 3, 3, 3, 2, 2, 1, 2, 2, 2, 2, 2, 1, 3, 1, 3, 3, 3, 3, 3,
    2, 2, 2, 2, 2, 2, 2, 2, 1, 2, 1, 2, 3, 3, 3, 3, 2, 2, 1, 2, 2, 2, 2, 2, 1, 3, 1, 3, 3, 3, 3, 3,
};

#define LEARN_AFTER 200     // instructions run from an unknown page before it is kept
#define SNAPS_PER_PAGE 12   // self-modifying pages stop being learned after this many versions

// Called before each instruction the interpreter runs: learns code pages and entry points.
static void note_missed(c64 *c) {
    m6502 *z = &c->cpu;
    if (z->nmi_pending || (z->irq_line && !(z->p & FI)) || !code_page(c, z->pc)) return;
    int p = z->pc >> 8;
    if (!c->page_owner[p]) {
        identify_page(c, p);
        if (!c->page_owner[p] && ++c->page_runs[p] >= LEARN_AFTER && c->page_snaps[p] < SNAPS_PER_PAGE && c->snap_count < 8000) {
            c->page_runs[p] = 0;
            c->page_snaps[p]++;
            if (add_snap(c, p, c->ram + (p << 8))) c->page_owner[p] = (uint16_t)c->snap_count;
        }
        if (!c->page_owner[p]) return;
    }
    struct c64_snap *sn = &c->snaps[c->page_owner[p] - 1];
    int off = z->pc & 0xFF;
    sn->entries[off >> 3] |= (uint8_t)(1 << (off & 7));
    // the instruction's bytes are code from now on
    int len = oplen[c->ram[z->pc]];
    sn->opmask[off >> 3] |= (uint8_t)(1 << (off & 7));
    for (int i = 0; i < len && off + i < 256; i++) {
        int b = off + i;
        if (!((sn->mask[b >> 3] >> (b & 7)) & 1)) {
            sn->mask[b >> 3] |= (uint8_t)(1 << (b & 7));
            sn->data[b] = c->ram[(p << 8) + b];
        }
    }
}

static void hook_fallback(m6502 *z) {
    c64 *c = (c64 *)z->userdata;
    int p = z->pc >> 8;
    if (code_page(c, z->pc) && !c->page_owner[p] && !c->page_checked[p]) {
        identify_page(c, p);
        if (c->page_owner[p] && c->snaps[c->page_owner[p] - 1].compiled) return;  // dispatch again, natively
    }
    c->interp_steps++;
    note_missed(c);
    interp_step(c);
}

// The compiled snapshot (bank) the code at z->pc belongs to, or one past the last.
static int hook_bank(m6502 *z) {
    c64 *c = (c64 *)z->userdata;
    if (!code_page(c, z->pc)) return c->compiled_count;
    uint16_t o = c->page_owner[z->pc >> 8];
    if (o && c->snaps[o - 1].compiled) return o - 1;
    return c->compiled_count;
}

static void hook_irq(m6502 *z) { m6502_take_interrupts(z); }

static int fetch_code(void *user, int bank, uint16_t a) {
    c64 *c = (c64 *)user;
    if (bank >= c->compiled_count) return -1;
    struct c64_snap *sn = &c->snaps[bank];
    if ((a >> 8) != sn->page) return -1;
    if (!((sn->mask[(a & 0xFF) >> 3] >> (a & 7)) & 1)) return -1;
    if ((sn->cvmask[(a & 0xFF) >> 3] >> (a & 7)) & 1) return PG_VOLATILE | sn->data[a & 0xFF];
    return sn->data[a & 0xFF];
}

// ---------------------------------------------------------------------------
// Disk image

static const int sectors_per_track[41] = {0, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21,
                                          19, 19, 19, 19, 19, 19, 19, 18, 18, 18, 18, 18, 18, 17, 17, 17, 17, 17,
                                          17, 17, 17, 17, 17};

static long sector_offset(int track, int sector, uint32_t size) {
    if (track < 1 || track > 40 || sector >= sectors_per_track[track]) return -1;
    long off = 0;
    for (int t = 1; t < track; t++) off += sectors_per_track[t];
    off = (off + sector) * 256;
    return off + 256 <= (long)size ? off : -1;
}

static int read_directory(c64 *c, const uint8_t *d, uint32_t size) {
    int cap = 0;
    int t = 18, s = 1, guard = 0;
    while (t && guard++ < 40) {
        long off = sector_offset(t, s, size);
        if (off < 0) break;
        const uint8_t *b = d + off;
        for (int i = 0; i < 8; i++) {
            const uint8_t *e = b + i * 32;
            if ((e[2] & 7) != 2) continue;  // PRG files only
            // read the file
            uint8_t *data = NULL;
            uint32_t len = 0, cap2 = 0;
            int ft = e[3], fs = e[4], g2 = 0;
            while (ft && g2++ < 800) {
                long fo = sector_offset(ft, fs, size);
                if (fo < 0) break;
                const uint8_t *sec = d + fo;
                int n = sec[0] ? 254 : (sec[1] >= 1 ? sec[1] - 1 : 0);
                if (len + (uint32_t)n > cap2) { cap2 = (len + (uint32_t)n) * 2 + 256; data = (uint8_t *)realloc(data, cap2); }
                memcpy(data + len, sec + 2, (size_t)n);
                len += (uint32_t)n;
                ft = sec[0]; fs = sec[1];
            }
            if (len < 2) { free(data); continue; }
            if (c->file_count == cap) { cap = cap ? cap * 2 : 64; c->files = (c64_file *)realloc(c->files, sizeof(c64_file) * (size_t)cap); }
            c64_file *f = &c->files[c->file_count++];
            memset(f, 0, sizeof *f);
            int k = 0;
            for (; k < 16 && e[5 + k] != 0xA0; k++) f->name[k] = (char)e[5 + k];
            f->name[k] = 0;
            f->load = (uint16_t)(data[0] | data[1] << 8);
            f->size = len - 2;
            f->data = (uint8_t *)malloc(f->size ? f->size : 1);
            memcpy(f->data, data + 2, f->size);
            free(data);
        }
        t = b[0]; s = b[1];
    }
    return c->file_count;
}

// ---------------------------------------------------------------------------

c64 *c64_create(const uint8_t *d64, uint32_t size, const char **error) {
    if (size < 174848) { *error = "This doesn't look like a C64 disk image (.d64)"; return NULL; }
    c64 *c = (c64 *)calloc(1, sizeof *c);
    if (!c) { *error = "Out of memory"; return NULL; }
    if (read_directory(c, d64, size) == 0 || c->file_count > 250) { c64_destroy(c); *error = "No programs found on the disk"; return NULL; }
    build_kernal(c);
    build_chargen(c);
    return c;
}

void c64_destroy(c64 *c) {
    if (!c) return;
    pg_native_free(&c->native);
    for (int i = 0; i < c->file_count; i++) free(c->files[i].data);
    free(c->files);
    free(c->snaps);
    free(c);
}

void c64_reset(c64 *c) {
    memset(c->ram, 0, sizeof c->ram);
    memset(c->color, 14, sizeof c->color);
    memset(c->vic, 0, sizeof c->vic);
    memset(c->cia, 0, sizeof c->cia);
    memset(c->sid, 0, sizeof c->sid);
    memset(c->voice, 0, sizeof c->voice);
    memset(c->page_owner, 0, sizeof c->page_owner);
    memset(c->page_checked, 0, sizeof c->page_checked);
    memset(c->page_runs, 0, sizeof c->page_runs);
    memset(c->page_snaps, 0, sizeof c->page_snaps);
    for (int i = 0; i < 3; i++) c->voice[i].shift = 0x7FFFF8;
    c->flt_low = c->flt_band = 0;
    c->sample_pos = 0;
    c->sid_clock = 0;
    c->dc_in = c->dc_out = 0;
    c->raster = 0;
    c->raster_cmp = 0;
    c->irq_flags = 0;
    c->frames = 0;
    c->frame_start = 0;
    c->halted = 0;
    c->error[0] = 0;
    c->serial_file = -1;
    c->cia_synced = 0;

    // the machine as BASIC leaves it after LOAD"*",8,1 and RUN
    c->port_dir = 0x2F;
    c->port_data = 0x37;
    c->vic[0x11] = 0x1B;
    c->vic[0x16] = 0xC8;
    c->vic[0x18] = 0x15;
    c->vic[0x20] = 14;
    c->vic[0x21] = 6;
    c->raster_cmp = 0x137;
    c->cia[0].latch[0] = c->cia[0].count[0] = 0x4025;  // 60 Hz jiffy interrupt
    c->cia[0].cra = 0x11 & ~0x10;
    c->cia[0].icr_mask = 1;
    c->cia[0].pra = 0x7F; c->cia[0].ddra = 0xFF; c->cia[0].prb = 0xFF;
    c->cia[1].pra = 0x97; c->cia[1].ddra = 0x3F;  // VIC bank 0
    c->cia[0].tod[3] = c->cia[1].tod[3] = 1;
    set_vectors(c);
    c->ram[0x286] = 14;
    c->ram[0x288] = 0x04;
    c->ram[0xBA] = 8;
    clear_screen(c);

    m6502 *z = &c->cpu;
    memset(z, 0, sizeof *z);
    z->read_byte = mem_read;
    z->write_byte = mem_write;
    z->userdata = c;
    z->decimal = 1;
    z->s = 0xF6;
    z->p = FU;

    // load the first program and RUN it: SYS address from its BASIC line
    int boot = 0;
    uint16_t end = load_file(c, boot, 0, 0);
    c->ram[0x2D] = (uint8_t)end; c->ram[0x2E] = (uint8_t)(end >> 8);
    uint16_t start = c->files[boot].load;
    if (start == 0x0801) {
        const uint8_t *p = c->ram + 0x0805;
        for (int i = 0; i < 32 && p[i]; i++)
            if (p[i] == 0x9E) {
                int n = 0, j = i + 1;
                while (p[j] == ' ' || p[j] == '(') j++;
                while (p[j] >= '0' && p[j] <= '9') n = n * 10 + (p[j++] - '0');
                start = (uint16_t)n;
                break;
            }
    }
    // return to a BRK-free spot if the program ever RTSes to BASIC
    push16(z, (uint16_t)(0xFCE2 - 1));
    z->pc = start;
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

// Learned code travels between sessions as a list of numbers (the app keeps
// it with the game, on the device): bits 29-30 say what each one is.
//   0: entry point     id << 8 | offset
//   1: content byte    id << 16 | index << 8 | byte
//   2: page            id << 8 | page
//   3: rewritten byte  id << 16 | index << 8 (an operand the program changes)
#define REC_ENTRY 0u
#define REC_BYTE 1u
#define REC_PAGE 2u
#define REC_VOLATILE 3u
#define MAX_COMPILED 700

int c64_recompile(c64 *c, const uint32_t *extra, int extra_count, int check_each_insn) {
    pg_native_free(&c->native);
    c->native_ok = 0;
    c->snap_count = c->compiled_count = 0;
    memset(c->page_owner, 0, sizeof c->page_owner);
    memset(c->page_checked, 0, sizeof c->page_checked);
    if (extra_count <= 0) {
        snprintf(c->status, sizeof c->status, "First run: the interpreter learns the game's code as you play");
        return 0;
    }
    // gather by id
    enum { IDS = 1 << 13 };
    int16_t *page = (int16_t *)malloc(sizeof(int16_t) * IDS);
    uint8_t *data = (uint8_t *)calloc(IDS, 256);
    uint8_t *have = (uint8_t *)calloc(IDS, 32);
    uint8_t *ent = (uint8_t *)calloc(IDS, 32);
    uint8_t *bad = (uint8_t *)calloc(IDS, 1);
    uint8_t *vol = (uint8_t *)calloc(IDS, 32);
    if (!page || !data || !have || !ent || !bad || !vol) {
        free(page); free(data); free(have); free(ent); free(bad); free(vol);
        snprintf(c->status, sizeof c->status, "Out of memory");
        return 0;
    }
    for (int i = 0; i < IDS; i++) page[i] = -1;
    for (int i = 0; i < extra_count; i++) {
        uint32_t v = extra[i], tag = (v >> 29) & 3;
        if (tag == REC_PAGE) {
            int id = (v >> 8) & 0x1FFF, pg = v & 0xFF;
            if (page[id] >= 0 && page[id] != pg) bad[id] = 1;
            page[id] = (int16_t)pg;
        } else if (tag == REC_BYTE) {
            int id = (v >> 16) & 0x1FFF, idx = (v >> 8) & 0xFF;
            uint8_t b = (uint8_t)v;
            if ((have[id * 32 + (idx >> 3)] >> (idx & 7)) & 1) { if (data[id * 256 + idx] != b) bad[id] = 1; }
            have[id * 32 + (idx >> 3)] |= (uint8_t)(1 << (idx & 7));
            data[id * 256 + idx] = b;
        } else if (tag == REC_VOLATILE) {
            int id = (v >> 16) & 0x1FFF, idx = (v >> 8) & 0xFF;
            vol[id * 32 + (idx >> 3)] |= (uint8_t)(1 << (idx & 7));
        } else if (tag == REC_ENTRY) {
            int id = (v >> 8) & 0x1FFF, off = v & 0xFF;
            ent[id * 32 + (off >> 3)] |= (uint8_t)(1 << (off & 7));
        }
    }
    int keys_cap = 4096, nkeys = 0;
    uint32_t *keys = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)keys_cap);
    for (int id = 0; id < IDS && c->snap_count < MAX_COMPILED; id++) {
        if (page[id] < 0 || bad[id]) continue;
        int any = 0;
        for (int k = 0; k < 32; k++) if (ent[id * 32 + k]) any = 1;
        if (!any) continue;
        struct c64_snap *sn = add_snap(c, page[id], data + id * 256);
        if (!sn) break;
        sn->id = (uint16_t)id;
        memcpy(sn->mask, have + id * 32, 32);
        memcpy(sn->opmask, ent + id * 32, 32);
        for (int k = 0; k < 32; k++) sn->vmask[k] = sn->cvmask[k] = (uint8_t)(vol[id * 32 + k] & sn->mask[k] & ~sn->opmask[k]);
        sn->compiled = 1;
        memcpy(sn->entries, ent + id * 32, 32);
        for (int off = 0; off < 256; off++)
            if ((sn->entries[off >> 3] >> (off & 7)) & 1) {
                if (nkeys == keys_cap) { keys_cap *= 2; keys = (uint32_t *)realloc(keys, sizeof(uint32_t) * (size_t)keys_cap); }
                keys[nkeys++] = (uint32_t)c->snap_count << 16 | (uint32_t)page[id] << 8 | (uint32_t)off;
            }
    }
    free(page); free(data); free(have); free(ent); free(bad); free(vol);
    c->compiled_count = c->snap_count;
    if (!c->compiled_count) {
        free(keys);
        snprintf(c->status, sizeof c->status, "No complete code pages yet; the interpreter keeps learning");
        return 0;
    }
    pg_window win = {0x0000, 0xFFFF, c->compiled_count};
    pg_m6502_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.fetch = fetch_code;
    cfg.user = c;
    cfg.window = &win;
    cfg.entries = keys;
    cfg.entry_count = nkeys;
    cfg.check_every_instruction = check_each_insn;
    cfg.bank_write_threshold = 1;  // any store outside the zero page may change code
    cfg.slot_size = 0x100;
    cfg.irq_every_instruction = 1;
    double t0 = now_ms();
    pg_recomp_result res;
    int rc = pg_m6502_recompile(&cfg, &res);
    free(keys);
    if (rc) { snprintf(c->status, sizeof c->status, "Recompiler failed; using the interpreter"); return 0; }
    double t1 = now_ms();
    pg_native_hooks hooks = {(void *)hook_fallback, (void *)hook_bank, (void *)hook_irq};
    rc = pg_native_build(&c->native, pg_m6502rt_text, pg_m6502_prelude, res.source, &hooks);
    double t2 = now_ms();
    c->translated = res.instructions;
    free(res.source);
    if (rc) { snprintf(c->status, sizeof c->status, "Native build failed, using the interpreter: %s", c->native.error); return 0; }
    c->native_ok = 1;
    snprintf(c->status, sizeof c->status, "Recompiled %d instructions from %d code pages (%.0f ms) and compiled them (%.0f ms)",
             res.instructions, c->compiled_count, t1 - t0, t2 - t1);
    return 1;
}

void c64_set_inputs(c64 *c, uint32_t bits) {
    if ((bits & (C64_LEFT | C64_RIGHT)) == (C64_LEFT | C64_RIGHT)) bits &= ~(uint32_t)(C64_LEFT | C64_RIGHT);
    if ((bits & (C64_UP | C64_DOWN)) == (C64_UP | C64_DOWN)) bits &= ~(uint32_t)(C64_UP | C64_DOWN);
    c->inputs = bits;
}

typedef void (*run_fn)(m6502 *z, unsigned long until);

static void run_cpu(c64 *c, unsigned long until) {
    m6502 *z = &c->cpu;
    if (c->halted) { if (z->cyc < until) z->cyc = until; return; }
    if (c->native_ok) {
        ((run_fn)c->native.run)(z, until);
    } else {
        while (z->cyc < until && !c->halted) { note_missed(c); interp_step(c); }
    }
    if (c->halted && z->cyc < until) z->cyc = until;
}

int c64_run_frame(c64 *c, uint32_t *pixels, int16_t *audio) {
    c->sample_count = 0;
    unsigned long base = c->frames * (unsigned long)(LINES * CYCLES_PER_LINE);
    for (int line = 0; line < LINES; line++) {
        c->raster = line;
        if (line == c->raster_cmp) { c->irq_flags |= 1; update_irq(c); }
        unsigned long start = base + (unsigned long)line * CYCLES_PER_LINE;
        // bad lines: the VIC takes 40 cycles to fetch the next text row
        int ys = c->vic[0x11] & 7;
        if ((c->vic[0x11] & 0x10) && line >= 0x30 && line <= 0xF7 && (line & 7) == ys) c->cpu.cyc += 40;
        cia_sync(c);
        run_cpu(c, start + CYCLES_PER_LINE);
        cia_sync(c);
        sid_catch_up(c);
        render_line(c, line);
    }
    c->frames++;
    if (c->frames % 5 == 0) { tod_tick(c, 0); tod_tick(c, 1); }
    for (int i = 0; i < C64_W * C64_H; i++) pixels[i] = palette[c->frame[i] & 15];
    memcpy(audio, c->samples, sizeof(int16_t) * (size_t)c->sample_count);
    return c->sample_count;
}

int c64_take_missed(c64 *c, uint32_t *out, int max) {
    int n = 0;
    for (int i = 0; i < c->snap_count; i++) {
        struct c64_snap *sn = &c->snaps[i];
        int any = 0;
        for (int k = 0; k < 32; k++) any |= sn->entries[k];
        if (!any || n + 600 > max) continue;
        out[n++] = REC_PAGE << 29 | (uint32_t)sn->id << 8 | sn->page;
        for (int b = 0; b < 256; b++)
            if ((sn->mask[b >> 3] >> (b & 7)) & 1) {
                out[n++] = REC_BYTE << 29 | (uint32_t)sn->id << 16 | (uint32_t)b << 8 | sn->data[b];
                if ((sn->vmask[b >> 3] >> (b & 7)) & 1) out[n++] = REC_VOLATILE << 29 | (uint32_t)sn->id << 16 | (uint32_t)b << 8;
            }
        for (int off = 0; off < 256; off++)
            if ((sn->entries[off >> 3] >> (off & 7)) & 1) out[n++] = REC_ENTRY << 29 | (uint32_t)sn->id << 8 | (uint32_t)off;
    }
    return n;
}

uint8_t c64_peek(c64 *c, uint32_t a) {
    if (a >= 0x1D000 && a < 0x1D040) return c->vic[a - 0x1D000];  // VIC registers, for the tap menus
    return c->ram[a & 0xFFFF];
}
