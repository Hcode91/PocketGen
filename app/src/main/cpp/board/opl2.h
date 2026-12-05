// C wrapper around ymfm's YM3812 / OPL2 (BSD-3-Clause, Aaron Giles), the
// AdLib card's chip. Timers count in chip clocks; one sample every 72.
#ifndef PG_OPL2_H
#define PG_OPL2_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct pg_opl2 pg_opl2;
pg_opl2 *pg_opl2_create(void);
void pg_opl2_destroy(pg_opl2 *o);
void pg_opl2_reset(pg_opl2 *o);
void pg_opl2_write(pg_opl2 *o, int offset, uint8_t v);  // 0: address, 1: data
uint8_t pg_opl2_read(pg_opl2 *o, int offset);           // status
// Advances the timers by 72 chip clocks and returns the next sample.
int32_t pg_opl2_step(pg_opl2 *o);
#ifdef __cplusplus
}
#endif
#endif
