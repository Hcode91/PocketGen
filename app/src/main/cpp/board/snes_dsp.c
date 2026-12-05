// SNES S-DSP. See snes_dsp.h.
#include "snes_dsp.h"

#include <math.h>
#include <string.h>

enum { ENV_RELEASE, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN };

// voice registers
#define V_VOLL 0
#define V_VOLR 1
#define V_PITCHL 2
#define V_PITCHH 3
#define V_SRCN 4
#define V_ADSR1 5
#define V_ADSR2 6
#define V_GAIN 7
#define V_ENVX 8
#define V_OUTX 9
// globals
#define G_MVOLL 0x0C
#define G_MVOLR 0x1C
#define G_EVOLL 0x2C
#define G_EVOLR 0x3C
#define G_KON 0x4C
#define G_KOFF 0x5C
#define G_FLG 0x6C
#define G_ENDX 0x7C
#define G_EFB 0x0D
#define G_PMON 0x2D
#define G_NON 0x3D
#define G_EON 0x4D
#define G_DIR 0x5D
#define G_ESA 0x6D
#define G_EDL 0x7D

// The interpolation kernel: a Gaussian bell over four samples, close to the
// one in the chip (its peak and tails match to within a few units).
static int16_t gauss[512];
static int gauss_ready;

static void make_gauss(void) {
    if (gauss_ready) return;
    double g[512], best = 0;
    for (int i = 0; i < 512; i++) {
        double d = (511 - i) / 256.0 + 1 / 512.0;
        g[i] = exp(-d * d / (2 * 0.63 * 0.63));
    }
    for (int o = 0; o < 256; o++) {
        double s = g[255 - o] + g[511 - o] + g[256 + o] + g[o];
        if (s > best) best = s;
    }
    for (int i = 0; i < 512; i++) gauss[i] = (int16_t)(g[i] * 2047 / best);
    gauss_ready = 1;
}

// Envelope and noise clock: rate 1..31 fires every counter_rates[rate] samples.
static const uint16_t counter_rates[32] = {
    0, 2048, 1536, 1280, 1024, 768, 640, 512, 384, 320, 256, 192, 160, 128, 96, 80,
    64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1,
};
static const uint16_t counter_offsets[32] = {
    1, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536,
    0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 536, 0, 1040, 0, 0,
};

static int tick(snes_dsp *d, int rate) {
    if (!rate) return 0;
    return ((unsigned)d->counter + counter_offsets[rate]) % counter_rates[rate] == 0;
}

static inline int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

#define VREG(n, r) d->reg[(n) << 4 | (r)]

void snes_dsp_reset(snes_dsp *d, uint8_t *aram) {
    make_gauss();
    memset(d, 0, sizeof *d);
    d->aram = aram;
    d->reg[G_FLG] = 0xE0;
    d->noise = 0x4000;
    d->echo_len = 4;
}

uint8_t snes_dsp_read(snes_dsp *d, uint8_t addr) { return d->reg[addr & 0x7F]; }

void snes_dsp_write(snes_dsp *d, uint8_t addr, uint8_t v) {
    if (addr >= 0x80) return;  // read-only mirror
    d->reg[addr] = v;
    if (addr == G_KON) d->kon_pending |= v;
    if (addr == G_ENDX) d->reg[G_ENDX] = 0;  // any write clears it
}

static void decode_block(snes_dsp *d, int n, snes_voice *v) {
    uint8_t *ram = d->aram;
    uint8_t header = ram[v->brr_addr];
    int shift = header >> 4, filter = (header >> 2) & 3;
    int p1 = v->buf[3], p2 = v->buf[2];
    for (int i = 0; i < 16; i++) {
        uint8_t b = ram[(uint16_t)(v->brr_addr + 1 + (i >> 1))];
        int s = (i & 1) ? (b & 15) : (b >> 4);
        if (s & 8) s -= 16;
        if (shift <= 12) s = (s << shift) >> 1;
        else s = s < 0 ? -2048 : 0;
        // predictors work on 15-bit samples (the stored ones are doubled)
        int q1 = p1, q2 = p2 >> 1;
        switch (filter) {
        case 1: s += q1 >> 1; s += (-q1) >> 5; break;
        case 2: s += q1; s -= q2; s += q2 >> 4; s += (q1 * -3) >> 6; break;
        case 3: s += q1; s -= q2; s += (q1 * -13) >> 7; s += (q2 * 3) >> 4; break;
        }
        s = clamp16(s);
        s = (int16_t)(s * 2);
        v->buf[4 + i] = s;
        p2 = p1;
        p1 = s;
    }
    v->have = 16;
    uint16_t dir = (uint16_t)(d->reg[G_DIR] << 8);
    if (header & 1) {
        d->reg[G_ENDX] |= (uint8_t)(1 << n);
        uint16_t e = (uint16_t)(dir + VREG(n, V_SRCN) * 4 + 2);
        v->brr_addr = (uint16_t)(ram[e] | ram[(uint16_t)(e + 1)] << 8);
        if (!(header & 2)) { v->env_mode = ENV_RELEASE; v->env = 0; }
    } else {
        v->brr_addr = (uint16_t)(v->brr_addr + 9);
    }
}

static void run_envelope(snes_dsp *d, int n, snes_voice *v) {
    int env = v->env;
    if (v->env_mode == ENV_RELEASE) {
        env -= 8;
        v->env = env < 0 ? 0 : env;
        return;
    }
    int rate, env_data = VREG(n, V_ADSR2);
    uint8_t adsr1 = VREG(n, V_ADSR1);
    if (adsr1 & 0x80) {
        if (v->env_mode >= ENV_DECAY) {
            env--;
            env -= env >> 8;
            rate = env_data & 0x1F;
            if (v->env_mode == ENV_DECAY) rate = ((adsr1 >> 3) & 0x0E) + 0x10;
        } else {
            rate = (adsr1 & 0x0F) * 2 + 1;
            env += rate < 31 ? 0x20 : 0x400;
        }
    } else {
        env_data = VREG(n, V_GAIN);
        int mode = env_data >> 5;
        if (mode < 4) {
            env = env_data * 0x10;
            rate = 31;
        } else {
            rate = env_data & 0x1F;
            if (mode == 4) env -= 0x20;
            else if (mode < 6) { env--; env -= env >> 8; }
            else {
                env += 0x20;
                if (mode > 6 && (unsigned)v->hidden_env >= 0x600) env += 0x8 - 0x20;
            }
        }
    }
    if ((env >> 8) == (env_data >> 5) && v->env_mode == ENV_DECAY) v->env_mode = ENV_SUSTAIN;
    v->hidden_env = env;
    if ((unsigned)env > 0x7FF) {
        env = env < 0 ? 0 : 0x7FF;
        if (v->env_mode == ENV_ATTACK) v->env_mode = ENV_DECAY;
    }
    if (tick(d, rate)) v->env = env;
}

void snes_dsp_sample(snes_dsp *d, int16_t *outl, int16_t *outr) {
    uint8_t *ram = d->aram;
    if (--d->counter < 0) d->counter = 0x77FF;
    uint8_t flg = d->reg[G_FLG];
    if (tick(d, flg & 0x1F)) {
        int fb = (d->noise << 13) ^ (d->noise << 14);
        d->noise = (fb & 0x4000) ^ (d->noise >> 1);
    }
    // key on and key off are looked at every other sample
    d->even ^= 1;
    if (d->even) {
        uint8_t kon = d->kon_pending, koff = d->reg[G_KOFF];
        d->kon_pending = 0;
        for (int n = 0; n < 8; n++) {
            snes_voice *v = &d->v[n];
            if (kon & (1 << n)) {
                uint16_t e = (uint16_t)((d->reg[G_DIR] << 8) + VREG(n, V_SRCN) * 4);
                v->brr_addr = (uint16_t)(ram[e] | ram[(uint16_t)(e + 1)] << 8);
                v->env = v->hidden_env = 0;
                v->env_mode = ENV_ATTACK;
                v->kon_delay = 5;
                v->pos = 0;
                v->have = 0;
                memset(v->buf, 0, sizeof v->buf);
                d->reg[G_ENDX] &= (uint8_t)~(1 << n);
            }
            if (koff & (1 << n)) v->env_mode = ENV_RELEASE;
        }
    }
    if (flg & 0x80) for (int n = 0; n < 8; n++) { d->v[n].env_mode = ENV_RELEASE; d->v[n].env = 0; }

    int main_l = 0, main_r = 0, echo_l = 0, echo_r = 0, prev_out = 0;
    for (int n = 0; n < 8; n++) {
        snes_voice *v = &d->v[n];
        int out = 0;
        if (v->kon_delay) {
            v->kon_delay--;
            if (!v->kon_delay) decode_block(d, n, v);
        } else {
            int pitch = (VREG(n, V_PITCHL) | VREG(n, V_PITCHH) << 8) & 0x3FFF;
            if (n && (d->reg[G_PMON] & (1 << n))) pitch += ((prev_out >> 5) * pitch) >> 10;
            // interpolate at the current position
            int i = (int)(v->pos >> 12), off = (int)(v->pos >> 4) & 0xFF;
            const int *in = &v->buf[i];
            int s = (gauss[255 - off] * in[0]) >> 11;
            s += (gauss[511 - off] * in[1]) >> 11;
            s += (gauss[256 + off] * in[2]) >> 11;
            s = (int16_t)s;
            s += (gauss[off] * in[3]) >> 11;
            s = clamp16(s) & ~1;
            if (d->reg[G_NON] & (1 << n)) s = (int16_t)(d->noise * 2);
            run_envelope(d, n, v);
            out = ((s * v->env) >> 11) & ~1;
            // advance, decoding the next block when the window runs past the buffer
            v->pos += (uint32_t)pitch;
            while ((int)(v->pos >> 12) + 3 >= 4 + v->have) {
                for (int k = 0; k < 4; k++) v->buf[k] = v->buf[v->have + k];
                v->pos -= (uint32_t)v->have << 12;
                decode_block(d, n, v);
            }
        }
        v->out = out;
        prev_out = out;
        VREG(n, V_OUTX) = (uint8_t)(out >> 8);
        VREG(n, V_ENVX) = (uint8_t)(v->env >> 4);
        int l = (out * (int8_t)VREG(n, V_VOLL)) >> 7;
        int r = (out * (int8_t)VREG(n, V_VOLR)) >> 7;
        main_l = clamp16(main_l + l);
        main_r = clamp16(main_r + r);
        if (d->reg[G_EON] & (1 << n)) { echo_l = clamp16(echo_l + l); echo_r = clamp16(echo_r + r); }
    }

    // echo: read the buffer, filter, mix, feed back
    uint16_t ea = (uint16_t)((d->reg[G_ESA] << 8) + d->echo_pos);
    int hp = d->echo_hist_pos = (d->echo_hist_pos + 1) & 7;
    d->echo_hist[hp][0] = (int16_t)(ram[ea] | ram[(uint16_t)(ea + 1)] << 8) >> 1;
    d->echo_hist[hp][1] = (int16_t)(ram[(uint16_t)(ea + 2)] | ram[(uint16_t)(ea + 3)] << 8) >> 1;
    int fl = 0, fr = 0;
    for (int k = 0; k < 8; k++) {
        int c = (int8_t)d->reg[k << 4 | 0x0F];
        const int *h = d->echo_hist[(hp + 1 + k) & 7];
        fl += (h[0] * c) >> 6;
        fr += (h[1] * c) >> 6;
    }
    fl = clamp16((int16_t)fl);
    fr = clamp16((int16_t)fr);
    int ol = clamp16(((main_l * (int8_t)d->reg[G_MVOLL]) >> 7) + ((fl * (int8_t)d->reg[G_EVOLL]) >> 7));
    int or_ = clamp16(((main_r * (int8_t)d->reg[G_MVOLR]) >> 7) + ((fr * (int8_t)d->reg[G_EVOLR]) >> 7));
    if (!(flg & 0x20)) {
        int wl = clamp16(echo_l + ((fl * (int8_t)d->reg[G_EFB]) >> 7)) & ~1;
        int wr = clamp16(echo_r + ((fr * (int8_t)d->reg[G_EFB]) >> 7)) & ~1;
        ram[ea] = (uint8_t)wl; ram[(uint16_t)(ea + 1)] = (uint8_t)(wl >> 8);
        ram[(uint16_t)(ea + 2)] = (uint8_t)wr; ram[(uint16_t)(ea + 3)] = (uint8_t)(wr >> 8);
    }
    if (!d->echo_pos) d->echo_len = (d->reg[G_EDL] & 15) ? (d->reg[G_EDL] & 15) * 0x800 : 4;
    d->echo_pos += 4;
    if (d->echo_pos >= d->echo_len) d->echo_pos = 0;
    if (flg & 0x40) ol = or_ = 0;
    *outl = (int16_t)ol;
    *outr = (int16_t)or_;
}
