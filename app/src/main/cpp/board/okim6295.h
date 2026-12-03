// OKI MSM6295 4-voice ADPCM player. Written for PocketGen from the chip's
// documented behaviour (phrase table, command bytes, ADPCM steps).
#ifndef PG_OKIM6295_H
#define PG_OKIM6295_H
#include <stdint.h>

typedef struct {
    int playing;
    uint32_t pos, end;   // nibble positions
    int signal, step;
    int volume;          // 0..32
} pg_oki_voice;

typedef struct {
    const uint8_t *rom;
    uint32_t rom_size;
    pg_oki_voice v[4];
    int command;         // phrase awaiting its voice byte, or -1
} pg_okim6295;

void pg_oki_init(pg_okim6295 *o, const uint8_t *rom, uint32_t size);
void pg_oki_write(pg_okim6295 *o, uint8_t data);
uint8_t pg_oki_read(const pg_okim6295 *o);
// One output sample (12-bit range per voice, summed).
int pg_oki_sample(pg_okim6295 *o);
#endif
