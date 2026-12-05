// SNES S-DSP: eight BRR sample voices with ADSR/GAIN envelopes, Gaussian
// interpolation, pitch modulation, noise and the echo FIR. One stereo sample
// per 32 SPC700 cycles (32 kHz). Written for PocketGen from the S-DSP
// description in fullsnes and Anomie's DSP notes; sample-accurate rather than
// cycle-accurate.
#ifndef PG_SNES_DSP_H
#define PG_SNES_DSP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int buf[20];          // 4 history samples + 16 decoded
    int have;             // decoded samples in buf after the history
    uint32_t pos;         // 12-bit fraction; integer part indexes buf after the history
    uint16_t brr_addr;    // next block
    int env, env_mode, hidden_env;
    int kon_delay;
    int out;              // last output, for pitch modulation
} snes_voice;

typedef struct snes_dsp {
    uint8_t reg[128];
    uint8_t *aram;        // 64 KB sound RAM
    snes_voice v[8];
    int counter;
    int noise;
    uint8_t kon_pending;
    int echo_pos, echo_len;
    int echo_hist[8][2], echo_hist_pos;
    int even;
} snes_dsp;

void snes_dsp_reset(snes_dsp *d, uint8_t *aram);
uint8_t snes_dsp_read(snes_dsp *d, uint8_t addr);
void snes_dsp_write(snes_dsp *d, uint8_t addr, uint8_t v);
// Produces one stereo sample.
void snes_dsp_sample(snes_dsp *d, int16_t *l, int16_t *r);

#ifdef __cplusplus
}
#endif
#endif
