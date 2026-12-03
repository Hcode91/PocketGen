// C wrapper around ymfm's YM2151 (BSD-3-Clause, Aaron Giles). Timers count in
// chip clocks; the board advances them with pg_ym2151_clock.
#ifndef PG_YM2151_H
#define PG_YM2151_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct pg_ym2151 pg_ym2151;
pg_ym2151 *pg_ym2151_create(void);
void pg_ym2151_destroy(pg_ym2151 *y);
void pg_ym2151_reset(pg_ym2151 *y);
void pg_ym2151_write(pg_ym2151 *y, int offset, uint8_t v);
uint8_t pg_ym2151_read(pg_ym2151 *y, int offset);
// Advances the timers by chip clocks.
void pg_ym2151_clock(pg_ym2151 *y, uint32_t clocks);
int pg_ym2151_irq(pg_ym2151 *y);
// One output sample (one every 64 chip clocks): left and right.
void pg_ym2151_generate(pg_ym2151 *y, int32_t *l, int32_t *r);
#ifdef __cplusplus
}
#endif
#endif
