// NES APU. See nes_apu.h.
#include "nes_apu.h"

#include <string.h>

static const uint8_t length_table[32] = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                                         12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
static const uint8_t duty_table[4][8] = {
    {0, 1, 0, 0, 0, 0, 0, 0}, {0, 1, 1, 0, 0, 0, 0, 0}, {0, 1, 1, 1, 1, 0, 0, 0}, {1, 0, 0, 1, 1, 1, 1, 1}};
static const uint8_t tri_table[32] = {15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0,
                                      0,  1,  2,  3,  4,  5,  6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
static const uint16_t noise_table[16] = {4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068};
static const uint16_t dmc_table[16] = {428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54};

void pg_apu_init(pg_nes_apu *a, double cpu_hz, int sample_rate) {
    int16_t *out = a->out;
    int cap = a->out_cap;
    uint8_t (*rd)(void *, uint16_t) = a->read;
    void *user = a->user;
    memset(a, 0, sizeof *a);
    a->out = out;
    a->out_cap = cap;
    a->read = rd;
    a->user = user;
    a->p[0].ones_complement = 1;
    a->n.lfsr = 1;
    a->d.rate = dmc_table[0];
    a->n.period = noise_table[0];
    a->d.silence = 1;
    a->cycles_per_sample = cpu_hz / sample_rate;
}

static void env_write(pg_apu_env *e, uint8_t v) {
    e->halt = e->env_loop = (v >> 5) & 1;
    e->env_const = (v >> 4) & 1;
    e->env_period = v & 15;
}
static int env_volume(const pg_apu_env *e) { return e->env_const ? e->env_period : e->env_decay; }
static void env_clock(pg_apu_env *e) {
    if (e->env_start) {
        e->env_start = 0;
        e->env_decay = 15;
        e->env_divider = e->env_period;
    } else if (e->env_divider == 0) {
        e->env_divider = e->env_period;
        if (e->env_decay) e->env_decay--;
        else if (e->env_loop) e->env_decay = 15;
    } else {
        e->env_divider--;
    }
}

static int sweep_target(const pg_apu_pulse *p) {
    int change = p->period >> p->sweep_shift;
    if (p->sweep_neg) return p->period - change - (p->ones_complement ? 1 : 0);
    return p->period + change;
}
static int pulse_muted(const pg_apu_pulse *p) { return p->period < 8 || sweep_target(p) > 0x7FF; }

void pg_apu_write(pg_nes_apu *a, uint16_t addr, uint8_t v) {
    if (addr < 0x4008) {
        pg_apu_pulse *p = &a->p[(addr >> 2) & 1];
        switch (addr & 3) {
        case 0: p->duty = v >> 6; env_write(&p->e, v); break;
        case 1:
            p->sweep_en = v >> 7; p->sweep_period = (v >> 4) & 7; p->sweep_neg = (v >> 3) & 1;
            p->sweep_shift = v & 7; p->sweep_reload = 1;
            break;
        case 2: p->period = (p->period & 0x700) | v; break;
        case 3:
            p->period = (p->period & 0xFF) | ((v & 7) << 8);
            if (a->enabled & (1 << ((addr >> 2) & 1))) p->e.length = length_table[v >> 3];
            p->step = 0;
            p->e.env_start = 1;
            break;
        }
        return;
    }
    switch (addr) {
    case 0x4008: a->t.halt = a->t.control = v >> 7; a->t.linear_reload_val = v & 0x7F; break;
    case 0x400A: a->t.period = (a->t.period & 0x700) | v; break;
    case 0x400B:
        a->t.period = (a->t.period & 0xFF) | ((v & 7) << 8);
        if (a->enabled & 4) a->t.length = length_table[v >> 3];
        a->t.linear_reload = 1;
        break;
    case 0x400C: env_write(&a->n.e, v); break;
    case 0x400E: a->n.mode = v >> 7; a->n.period = noise_table[v & 15]; break;
    case 0x400F:
        if (a->enabled & 8) a->n.e.length = length_table[v >> 3];
        a->n.e.env_start = 1;
        break;
    case 0x4010: a->d.irq_en = v >> 7; a->d.loop = (v >> 6) & 1; a->d.rate = dmc_table[v & 15]; break;
    case 0x4011: a->d.output = v & 0x7F; break;
    case 0x4012: a->d.addr_start = (uint16_t)(0xC000 + v * 64); break;
    case 0x4013: a->d.len_start = v * 16 + 1; break;
    case 0x4015:
        a->enabled = v & 0x1F;
        if (!(v & 1)) a->p[0].e.length = 0;
        if (!(v & 2)) a->p[1].e.length = 0;
        if (!(v & 4)) a->t.length = 0;
        if (!(v & 8)) a->n.e.length = 0;
        if (!(v & 16)) a->d.remaining = 0;
        else if (a->d.remaining == 0) { a->d.addr = a->d.addr_start; a->d.remaining = a->d.len_start; }
        break;
    case 0x4017:
        a->seq_mode = v >> 7;
        a->irq_inhibit = (v >> 6) & 1;
        a->seq_cycle = 0;
        break;
    }
}

uint8_t pg_apu_status(pg_nes_apu *a) {
    return (uint8_t)((a->p[0].e.length > 0) | ((a->p[1].e.length > 0) << 1) | ((a->t.length > 0) << 2) |
                     ((a->n.e.length > 0) << 3) | ((a->d.remaining > 0) << 4));
}

static void quarter_frame(pg_nes_apu *a) {
    env_clock(&a->p[0].e);
    env_clock(&a->p[1].e);
    env_clock(&a->n.e);
    if (a->t.linear_reload) a->t.linear = a->t.linear_reload_val;
    else if (a->t.linear) a->t.linear--;
    if (!a->t.control) a->t.linear_reload = 0;
}

static void half_frame(pg_nes_apu *a) {
    for (int i = 0; i < 2; i++) {
        pg_apu_pulse *p = &a->p[i];
        if (p->e.length && !p->e.halt) p->e.length--;
        if (p->sweep_div == 0 && p->sweep_en && p->sweep_shift && !pulse_muted(p)) p->period = sweep_target(p);
        if (p->sweep_div == 0 || p->sweep_reload) { p->sweep_div = p->sweep_period; p->sweep_reload = 0; }
        else p->sweep_div--;
    }
    if (a->t.length && !a->t.halt) a->t.length--;
    if (a->n.e.length && !a->n.e.halt) a->n.e.length--;
}

static void sequencer(pg_nes_apu *a) {
    // Steps at CPU cycles 7457, 14913, 22371, 29829 (4-step) / 37281 (5-step).
    a->seq_cycle++;
    int c = a->seq_cycle;
    if (c == 7457) quarter_frame(a);
    else if (c == 14913) { quarter_frame(a); half_frame(a); }
    else if (c == 22371) quarter_frame(a);
    else if (!a->seq_mode && c == 29829) { quarter_frame(a); half_frame(a); a->seq_cycle = 0; }
    else if (a->seq_mode && c == 37281) { quarter_frame(a); half_frame(a); a->seq_cycle = 0; }
}

static void dmc_clock(pg_nes_apu *a) {
    pg_apu_dmc *d = &a->d;
    if (!d->buffer_full && d->remaining > 0 && a->read) {
        d->buffer = a->read(a->user, d->addr);
        d->buffer_full = 1;
        d->addr = (uint16_t)(d->addr == 0xFFFF ? 0x8000 : d->addr + 1);
        if (--d->remaining == 0 && d->loop) { d->addr = d->addr_start; d->remaining = d->len_start; }
    }
    if (--d->timer > 0) return;
    d->timer = d->rate;
    if (!d->silence) {
        if (d->shift & 1) { if (d->output <= 125) d->output += 2; }
        else { if (d->output >= 2) d->output -= 2; }
    }
    d->shift >>= 1;
    if (--d->bits <= 0) {
        d->bits = 8;
        if (d->buffer_full) { d->silence = 0; d->shift = d->buffer; d->buffer_full = 0; }
        else d->silence = 1;
    }
}

static float mix(pg_nes_apu *a) {
    int p0 = 0, p1 = 0, t, n = 0;
    for (int i = 0; i < 2; i++) {
        pg_apu_pulse *p = &a->p[i];
        int v = (p->e.length && !pulse_muted(p) && duty_table[p->duty][p->step]) ? env_volume(&p->e) : 0;
        if (i == 0) p0 = v; else p1 = v;
    }
    t = tri_table[a->t.step];
    if (a->n.e.length && !(a->n.lfsr & 1)) n = env_volume(&a->n.e);
    float pulse = (p0 + p1) ? 95.88f / (8128.0f / (float)(p0 + p1) + 100.0f) : 0.0f;
    float tnd_in = t / 8227.0f + n / 12241.0f + a->d.output / 22638.0f;
    float tnd = tnd_in > 0 ? 159.79f / (1.0f / tnd_in + 100.0f) : 0.0f;
    return pulse + tnd;
}

void pg_apu_run(pg_nes_apu *a, int cycles) {
    for (int c = 0; c < cycles; c++) {
        sequencer(a);
        // triangle timer ticks every CPU cycle
        if (--a->t.timer <= 0) {
            a->t.timer = a->t.period + 1;
            if (a->t.length && a->t.linear && a->t.period > 1) a->t.step = (a->t.step + 1) & 31;
        }
        // noise periods are given in CPU cycles
        if (--a->n.timer <= 0) {
            a->n.timer = a->n.period;
            int fb = (a->n.lfsr & 1) ^ ((a->n.lfsr >> (a->n.mode ? 6 : 1)) & 1);
            a->n.lfsr = (uint16_t)((a->n.lfsr >> 1) | (fb << 14));
        }
        // pulse timers tick every other CPU cycle (APU cycles)
        a->even ^= 1;
        if (a->even) {
            for (int i = 0; i < 2; i++) {
                pg_apu_pulse *p = &a->p[i];
                if (--p->timer <= 0) { p->timer = p->period + 1; p->step = (p->step + 7) & 7; }
            }
        }
        dmc_clock(a);

        a->sum += mix(a);
        a->sum_n++;
        a->sample_acc += 1.0;
        if (a->sample_acc >= a->cycles_per_sample) {
            a->sample_acc -= a->cycles_per_sample;
            float s = a->sum / (float)a->sum_n;
            a->sum = 0;
            a->sum_n = 0;
            // DC blocker
            float o = s - a->hp_prev_in + 0.996f * a->hp_prev_out;
            a->hp_prev_in = s;
            a->hp_prev_out = o;
            int v = (int)(o * 1.6f * 32767.0f);
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            if (a->out && a->out_count < a->out_cap) a->out[a->out_count++] = (int16_t)v;
        }
    }
}
