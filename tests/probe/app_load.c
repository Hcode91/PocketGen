// Loads Appoooh from a folder of loose ROM files (MAME set "appoooh").
#include <stdio.h>
#include <stdlib.h>
#include "../../app/src/main/cpp/board/appoooh.h"
typedef struct { const char *name; int region; unsigned offset, size; } romfile;
appoooh *app_load(const char *dir) {
    static const romfile files[] = {
        {"epr-5906.bin", 0, 0x00000, 0x2000}, {"epr-5907.bin", 0, 0x02000, 0x2000}, {"epr-5908.bin", 0, 0x04000, 0x2000},
        {"epr-5909.bin", 0, 0x06000, 0x2000}, {"epr-5910.bin", 0, 0x08000, 0x2000}, {"epr-5911.bin", 0, 0x0a000, 0x2000},
        {"epr-5913.bin", 0, 0x0c000, 0x2000}, {"epr-5912.bin", 0, 0x10000, 0x2000}, {"epr-5914.bin", 0, 0x12000, 0x2000},
        {"epr-5895.bin", 1, 0x0000, 0x4000}, {"epr-5896.bin", 1, 0x4000, 0x4000}, {"epr-5897.bin", 1, 0x8000, 0x4000},
        {"epr-5898.bin", 2, 0x0000, 0x4000}, {"epr-5899.bin", 2, 0x4000, 0x4000}, {"epr-5900.bin", 2, 0x8000, 0x4000},
        {"pr5921.prm", 3, 0x000, 0x20}, {"pr5922.prm", 3, 0x020, 0x100}, {"pr5923.prm", 3, 0x120, 0x100},
        {"epr-5901.bin", 4, 0x0000, 0x2000}, {"epr-5902.bin", 4, 0x2000, 0x2000}, {"epr-5903.bin", 4, 0x4000, 0x2000},
        {"epr-5904.bin", 4, 0x6000, 0x2000}, {"epr-5905.bin", 4, 0x8000, 0x2000}, {0, 0, 0, 0}};
    appoooh *a = appoooh_create();
    if (!a) return NULL;
    uint8_t *reg[5] = {a->cpu, a->gfx1, a->gfx2, a->proms, a->adpcm};
    for (const romfile *r = files; r->name; r++) {
        char p[512]; snprintf(p, sizeof p, "%s/%s", dir, r->name);
        FILE *f = fopen(p, "rb");
        if (!f || fread(reg[r->region] + r->offset, 1, r->size, f) != r->size) { printf("missing %s\n", p); return NULL; }
        fclose(f);
    }
    return a;
}
