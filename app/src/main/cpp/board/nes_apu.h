// NES APU (2A03 sound): two pulse channels, triangle, noise and DMC, with the
// frame sequencer and the standard non-linear mixer. Written for PocketGen
// from the NESdev wiki's APU documentation.
#ifndef PG_NES_APU_H
#define PG_NES_APU_H
#include <stdint.h>

typedef struct {
    // envelope
    int env_start, env_loop, env_const, env_period, env_divider, env_decay;
    int length, halt;
} pg_apu_env;

typedef struct {
    pg_apu_env e;
    int duty, step, timer, period;
    int sweep_en, sweep_period, sweep_neg, sweep_shift, sweep_div, sweep_reload;
    int ones_complement;  // pulse 1 negates with one's complement
} pg_apu_pulse;

typedef struct {
    int length, halt, control;
    int linear, linear_reload_val, linear_reload;
    int timer, period, step;
} pg_apu_tri;

typedef struct {
    pg_apu_env e;
    int mode, period, timer;
    uint16_t lfsr;
} pg_apu_noise;

typedef struct {
    int irq_en, loop, rate, timer;
    int output;
    uint16_t addr_start, addr;
    int len_start, remaining;
    int buffer, buffer_full;
    int shift, bits, silence;
} pg_apu_dmc;

typedef struct {
    pg_apu_pulse p[2];
    pg_apu_tri t;
    pg_apu_noise n;
    pg_apu_dmc d;
    int enabled;          // $4015 bits
    int seq_mode, seq_cycle, irq_inhibit;
    int even;             // pulse/noise/DMC timers tick every other CPU cycle

    // DMC reads go through the CPU bus
    uint8_t (*read)(void *user, uint16_t addr);
    void *user;

    // resampling to the output rate
    double sample_acc, cycles_per_sample;
    float sum;
    int sum_n;
    float hp_prev_in, hp_prev_out;
    int16_t *out;
    int out_count, out_cap;
} pg_nes_apu;

void pg_apu_init(pg_nes_apu *a, double cpu_hz, int sample_rate);
void pg_apu_write(pg_nes_apu *a, uint16_t addr, uint8_t v);
uint8_t pg_apu_status(pg_nes_apu *a);
// Advance by `cycles` CPU cycles, appending samples to a->out.
void pg_apu_run(pg_nes_apu *a, int cycles);
#endif
