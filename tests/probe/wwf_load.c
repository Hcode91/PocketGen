// Loads WWF Superstars from a folder of loose ROM files (Europe set).
#include <stdio.h>
#include "../../app/src/main/cpp/board/wwfsstar.h"
typedef struct { const char *name; int region; unsigned offset, size, step; } romfile;
wwfsstar *wwf_load(const char *dir) {
    static const romfile eu[] = {
        {"24ac-0_j-1.34", 0, 0, 0x20000, 2}, {"24ad-0_j-1.35", 0, 1, 0x20000, 2}, {"24ab-0.12", 1, 0, 0x8000, 1},
        {"24a9-0.46", 2, 0, 0x20000, 1}, {"24j8-0.45", 2, 0x20000, 0x20000, 1}, {"24aa-0.58", 3, 0, 0x20000, 1},
        {"c951.114", 4, 0, 0x80000, 1}, {"24j4-0.115", 4, 0x80000, 0x40000, 1}, {"24j5-0.116", 4, 0xC0000, 0x40000, 1},
        {"c950.117", 4, 0x100000, 0x80000, 1}, {"24j2-0.118", 4, 0x180000, 0x40000, 1}, {"24j3-0.119", 4, 0x1C0000, 0x40000, 1},
        {"24j7-0.113", 5, 0, 0x40000, 1}, {"24j6-0.112", 5, 0x40000, 0x40000, 1}, {0, 0, 0, 0, 0}};
    wwfsstar *w = wwfsstar_create();
    uint8_t *reg[6] = {w->maincpu, w->audiocpu, w->oki_rom, w->fgtiles, w->sprites, w->bgtiles};
    static uint8_t buf[0x80000];
    for (const romfile *r = eu; r->name; r++) {
        char p[512]; snprintf(p, sizeof p, "%s/%s", dir, r->name);
        FILE *f = fopen(p, "rb");
        if (!f || fread(buf, 1, r->size, f) != r->size) { printf("missing %s\n", p); return NULL; }
        fclose(f);
        for (unsigned i = 0; i < r->size; i++) reg[r->region][r->offset + i * r->step] = buf[i];
    }
    return w;
}
