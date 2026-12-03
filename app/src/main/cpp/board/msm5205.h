// OKI MSM5205 ADPCM decoder.
// Behaviour follows MAME's msm5205.cpp (BSD-3-Clause, Aaron Giles and
// contributors): 4-bit ADPCM, 49 step sizes, 12-bit signal, 10-bit DAC.
#ifndef PG_MSM5205_H
#define PG_MSM5205_H
#include <stdint.h>

typedef struct {
    int diff_lookup[49 * 16];
    int data;
    int reset;
    int signal;
    int step;
} pg_msm5205;

void pg_msm5205_init(pg_msm5205 *m);
// Decode one sample with the current data nibble (call at the VCK rate).
void pg_msm5205_update(pg_msm5205 *m);
// Output level, -1.0 .. 1.0.
float pg_msm5205_output(const pg_msm5205 *m);
#endif
