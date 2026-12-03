// SN76489A. See sn76489.h for provenance.
#include "sn76489.h"

#include <string.h>

static void init_common(pg_sn76489 *c, uint32_t feedback, uint32_t tap1, uint32_t tap2) {
    memset(c, 0, sizeof *c);
    c->feedback_mask = feedback;
    c->tap1 = tap1;
    c->tap2 = tap2;
    double out = 0x7fff / 4;
    for (int i = 0; i < 15; i++) {
        c->vol_table[i] = (int32_t)(out > 0x7fff / 4 ? 0x7fff / 4 : out);
        out /= 1.258925412;  // 2 dB per step
    }
    c->vol_table[15] = 0;
    for (int i = 0; i < 4; i++) {
        c->period[i] = i == 3 ? 0 : 0x400;
        c->volume[i] = c->vol_table[c->reg[i * 2 + 1]];
    }
    c->rng = c->feedback_mask;
    c->output[3] = (int32_t)(c->rng & 1);
}

void pg_sn76489_init(pg_sn76489 *c) { init_common(c, 0x10000u, 0x04u, 0x08u); }
void pg_sn76489_init_sega(pg_sn76489 *c) { init_common(c, 0x8000u, 0x01u, 0x08u); }

void pg_sn76489_write(pg_sn76489 *c, uint8_t data) {
    int r;
    if (data & 0x80) {
        r = (data & 0x70) >> 4;
        c->last_reg = r;
        c->reg[r] = (c->reg[r] & 0x3f0) | (data & 0x0f);
    } else {
        r = c->last_reg;
    }
    int ch = r >> 1;
    switch (r) {
    case 0: case 2: case 4:
        if (!(data & 0x80)) c->reg[r] = (c->reg[r] & 0x0f) | ((data & 0x3f) << 4);
        c->period[ch] = c->reg[r] != 0 ? c->reg[r] : 0x400;
        if (r == 4 && (c->reg[6] & 0x03) == 0x03) c->period[3] = c->period[2] << 1;
        break;
    case 1: case 3: case 5: case 7:
        c->volume[ch] = c->vol_table[data & 0x0f];
        if (!(data & 0x80)) c->reg[r] = (c->reg[r] & 0x3f0) | (data & 0x0f);
        break;
    case 6: {
        if (!(data & 0x80)) c->reg[r] = (c->reg[r] & 0x3f0) | (data & 0x0f);
        int n = c->reg[6];
        c->period[3] = ((n & 3) == 3) ? (c->period[2] << 1) : (1 << (5 + (n & 3)));
        c->rng = c->feedback_mask;
        c->output[3] = (int32_t)(c->rng & 1);
    } break;
    }
}

int32_t pg_sn76489_tick(pg_sn76489 *c) {
    for (int i = 0; i < 3; i++) {
        if (--c->count[i] <= 0) {
            c->output[i] ^= 1;
            c->count[i] = c->period[i];
        }
    }
    if (--c->count[3] <= 0) {
        int t1 = (c->rng & c->tap1) != 0;
        int t2 = ((c->rng & c->tap2) != 0) && ((c->reg[6] >> 2) & 1);
        c->rng >>= 1;
        if (t1 != t2) c->rng |= c->feedback_mask;
        c->output[3] = (int32_t)(c->rng & 1);
        c->count[3] = c->period[3];
    }
    return (c->output[0] ? c->volume[0] : 0) + (c->output[1] ? c->volume[1] : 0) +
           (c->output[2] ? c->volume[2] : 0) + (c->output[3] ? c->volume[3] : 0);
}
