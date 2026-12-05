// Sony SPC700, the SNES sound CPU. Interpreted (its program lives in sound
// RAM). Written for PocketGen from the SPC700 documentation in fullsnes and
// checked against the SPC700 SingleStepTests.
#ifndef PG_SPC700_H
#define PG_SPC700_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SP_C 0x01
#define SP_Z 0x02
#define SP_I 0x04
#define SP_H 0x08
#define SP_B 0x10
#define SP_P 0x20
#define SP_V 0x40
#define SP_N 0x80

typedef struct spc700 {
    uint8_t a, x, y, sp, psw;
    uint16_t pc;
    uint8_t halted;            // SLEEP or STOP
    unsigned long cyc;         // SPC700 cycles (1.024 MHz)
    void *userdata;
    uint8_t (*read)(void *u, uint16_t a);
    void (*write)(void *u, uint16_t a, uint8_t v);
} spc700;

// Executes one instruction and returns its cycles.
int spc700_exec(spc700 *s);

#ifdef __cplusplus
}
#endif
#endif
