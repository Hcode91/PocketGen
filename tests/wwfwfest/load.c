// Loads WWF WrestleFest (MAME set "wwfwfest", World) from a folder of loose ROM files.
#include <stdio.h>
#include "../../app/src/main/cpp/board/wwfwfest.h"
typedef struct { const char *name; int region; unsigned offset, size, step; } romfile;
wwfwfest *wf_load(const char *dir) {
    static const romfile set[] = {
        {"31e14-0.ic18", 0, 0, 0x40000, 2}, {"31e13-0.ic19", 0, 1, 0x40000, 2}, {"31a11-2.ic42", 1, 0, 0x10000, 1},
        {"31j10.ic73", 2, 0, 0x80000, 1}, {"31e12-0.ic33", 3, 0, 0x20000, 1},
        {"31j3.ic9", 4, 0x000000, 0x100000, 1}, {"31j2.ic8", 4, 0x100000, 0x100000, 1}, {"31j5.ic11", 4, 0x200000, 0x100000, 1},
        {"31j4.ic10", 4, 0x300000, 0x100000, 1}, {"31j6.ic12", 4, 0x400000, 0x100000, 1}, {"31j7.ic13", 4, 0x500000, 0x100000, 1},
        {"31j9.ic15", 4, 0x600000, 0x100000, 1}, {"31j8.ic14", 4, 0x700000, 0x100000, 1},
        {"31j0.ic1", 5, 0x40000, 0x40000, 1}, {"31j1.ic2", 5, 0x00000, 0x40000, 1}, {0, 0, 0, 0, 0}};
    wwfwfest *w = wwfwfest_create();
    uint8_t *reg[6] = {w->maincpu, w->audiocpu, w->oki_rom, w->gfx1, w->gfx2, w->gfx3};
    static uint8_t buf[0x100000];
    for (const romfile *r = set; r->name; r++) {
        char p[512]; snprintf(p, sizeof p, "%s/%s", dir, r->name);
        FILE *f = fopen(p, "rb");
        if (!f || fread(buf, 1, r->size, f) != r->size) { printf("missing %s\n", p); return NULL; }
        fclose(f);
        for (unsigned i = 0; i < r->size; i++) reg[r->region][r->offset + i * r->step] = buf[i];
    }
    return w;
}
