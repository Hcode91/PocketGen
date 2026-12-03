// See okim6295.h.
#include "okim6295.h"

#include <math.h>
#include <string.h>

static int steps[49];
static int ready;
static const int index_shift[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
static const int volumes[16] = {32, 22, 16, 11, 8, 6, 4, 3, 2, 0, 0, 0, 0, 0, 0, 0};

static void tables(void) {
    if (ready) return;
    // step = 16 * 1.1^n, as on the chip
    for (int i = 0; i < 49; i++) steps[i] = (int)floor(16.0 * pow(11.0 / 10.0, (double)i));
    ready = 1;
}

void pg_oki_init(pg_okim6295 *o, const uint8_t *rom, uint32_t size) {
    tables();
    memset(o, 0, sizeof *o);
    o->rom = rom;
    o->rom_size = size;
    o->command = -1;
}

static uint8_t rom_at(const pg_okim6295 *o, uint32_t a) { return a < o->rom_size ? o->rom[a] : 0; }

void pg_oki_write(pg_okim6295 *o, uint8_t data) {
    if (o->command >= 0) {
        uint32_t base = (uint32_t)o->command * 8;
        uint32_t start = ((uint32_t)rom_at(o, base) << 16 | (uint32_t)rom_at(o, base + 1) << 8 | rom_at(o, base + 2)) & 0x3FFFF;
        uint32_t stop = ((uint32_t)rom_at(o, base + 3) << 16 | (uint32_t)rom_at(o, base + 4) << 8 | rom_at(o, base + 5)) & 0x3FFFF;
        for (int i = 0; i < 4; i++) {
            if (!(data & (0x10 << i))) continue;
            pg_oki_voice *v = &o->v[i];
            if (v->playing || start >= stop) continue;
            v->playing = 1;
            v->pos = start * 2;
            v->end = (stop + 1) * 2;
            v->signal = -2;
            v->step = 0;
            v->volume = volumes[data & 0x0F];
        }
        o->command = -1;
    } else if (data & 0x80) {
        o->command = data & 0x7F;
    } else {
        for (int i = 0; i < 4; i++)
            if (data & (0x08 << i)) o->v[i].playing = 0;
    }
}

uint8_t pg_oki_read(const pg_okim6295 *o) {
    uint8_t r = 0xF0;
    for (int i = 0; i < 4; i++) if (o->v[i].playing) r |= (uint8_t)(1 << i);
    return r;
}

static int clock_voice(pg_oki_voice *v, uint8_t byte) {
    int nib = (v->pos & 1) ? (byte & 0x0F) : (byte >> 4);
    int ss = steps[v->step];
    int diff = ss / 8;
    if (nib & 1) diff += ss / 4;
    if (nib & 2) diff += ss / 2;
    if (nib & 4) diff += ss;
    if (nib & 8) diff = -diff;
    v->signal += diff;
    if (v->signal > 2047) v->signal = 2047;
    if (v->signal < -2048) v->signal = -2048;
    v->step += index_shift[nib & 7];
    if (v->step < 0) v->step = 0;
    if (v->step > 48) v->step = 48;
    return v->signal;
}

int pg_oki_sample(pg_okim6295 *o) {
    int out = 0;
    for (int i = 0; i < 4; i++) {
        pg_oki_voice *v = &o->v[i];
        if (!v->playing) continue;
        int s = clock_voice(v, rom_at(o, v->pos >> 1));
        v->pos++;
        if (v->pos >= v->end) v->playing = 0;
        out += s * v->volume / 32;
    }
    return out;
}
