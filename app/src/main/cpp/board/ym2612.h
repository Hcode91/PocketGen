// C wrapper around ymfm's YM2612 (BSD-3-Clause, Aaron Giles). Timers count in
// chip clocks; the board advances them with pg_ym2612_clock.
#ifndef PG_YM2612_H
#define PG_YM2612_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct pg_ym2612 pg_ym2612;
pg_ym2612 *pg_ym2612_create(void);
void pg_ym2612_destroy(pg_ym2612 *y);
void pg_ym2612_reset(pg_ym2612 *y);
void pg_ym2612_write(pg_ym2612 *y, int offset, uint8_t v);  // offset 0-3
uint8_t pg_ym2612_read(pg_ym2612 *y, int offset);
// Advances the timers by chip clocks.
void pg_ym2612_clock(pg_ym2612 *y, uint32_t clocks);
// One output sample (one every 144 chip clocks): left and right.
void pg_ym2612_generate(pg_ym2612 *y, int32_t *l, int32_t *r);
#ifdef __cplusplus
}
#endif
#endif
