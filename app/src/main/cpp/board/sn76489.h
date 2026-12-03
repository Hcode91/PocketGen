// Texas Instruments SN76489A sound chip.
// Behaviour follows MAME's sn76496.cpp (BSD-3-Clause, Nicola Salmoria and
// contributors) for the SN76489A configuration: 15-bit LFSR with taps on bits
// 2 and 3, clock divided by 8 before the /2 sample clock.
#ifndef PG_SN76489_H
#define PG_SN76489_H
#include <stdint.h>

typedef struct {
    int32_t vol_table[16];
    int32_t reg[8];
    int32_t last_reg;
    int32_t volume[4];
    uint32_t rng;
    int32_t period[4];
    int32_t count[4];
    int32_t output[4];
    int32_t current_clock;
    uint32_t feedback_mask, tap1, tap2;
} pg_sn76489;

void pg_sn76489_init(pg_sn76489 *c);
// Sega's PSG in the Master System VDP (MAME "segapsg"): 16-bit LFSR, taps on
// bits 0 and 3.
void pg_sn76489_init_sega(pg_sn76489 *c);
void pg_sn76489_write(pg_sn76489 *c, uint8_t data);
// Advances one divided clock (input clock / 16) and returns the mixed output,
// 0..32767.
int32_t pg_sn76489_tick(pg_sn76489 *c);
#endif
