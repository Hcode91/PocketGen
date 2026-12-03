// Shared test machine for the Z80 differential test.
//   0000-3FFF ROM
//   4000-5FFF ROM window, 2 banks, selected by OUT (0xFE) bit 0
//   6000-7FFF ROM
//   8000-FFFF RAM
#ifndef TEST_ENV_H
#define TEST_ENV_H
#include <stdint.h>

typedef struct {
    uint8_t rom[0xA000];   // 0x8000 normal + 0x2000 for window bank 1
    uint8_t ram[0x8000];
    int bank;
    uint64_t port_hash;
} env;

typedef struct {
    uint16_t pc, sp, ix, iy, wz;
    uint8_t a, f, b, c, d, e, h, l;
    uint8_t a_, f_, b_, c_, d_, e_, h_, l_;
    uint8_t i, r, iff1, iff2, im, halted, iff_delay;
    unsigned long cyc;
} ts_state;

static inline uint8_t env_read(void *u, uint16_t a) {
    env *e = (env *)u;
    if (a < 0x4000) return e->rom[a];
    if (a < 0x6000) return e->bank ? e->rom[0x8000 + (a - 0x4000)] : e->rom[a];
    if (a < 0x8000) return e->rom[a];
    return e->ram[a - 0x8000];
}

static inline void env_write(void *u, uint16_t a, uint8_t v) {
    env *e = (env *)u;
    if (a >= 0x8000) e->ram[a - 0x8000] = v;
}

static inline uint8_t env_in(env *e, uint8_t port) {
    (void)e;
    return (uint8_t)(port * 37u + 11u);
}

static inline void env_out(env *e, uint8_t port, uint8_t v) {
    e->port_hash = e->port_hash * 1099511628211ull ^ (uint64_t)((port << 8) | v);
    if (port == 0xFE) e->bank = v & 1;
}

// Run the reference interpreter (pristine superzazu/z80) until cyc >= until.
void oracle_run(ts_state *s, env *e, unsigned long until);
#endif
