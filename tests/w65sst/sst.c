// Runs the 65816 SingleStepTests (converted by convert.py) against the
// interpreter: registers, memory and cycle count after each instruction.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/w65816/w65.h"

static uint8_t *mem;
static uint8_t rd(void *u, uint32_t a) { w65 *z = (w65 *)u; z->cyc++; return mem[a]; }
static void wr(void *u, uint32_t a, uint8_t v) { w65 *z = (w65 *)u; z->cyc++; mem[a] = v; }

typedef struct { uint16_t pc, s, a, x, y, d; uint8_t p, dbr, pbr, e; int n; uint32_t ra[4096]; uint8_t rv[4096]; } st;

static int rd_state(FILE *f, st *s) {
    uint8_t b[19];
    if (fread(b, 1, 19, f) != 19) return 0;
    s->pc = (uint16_t)(b[0] | b[1] << 8); s->s = (uint16_t)(b[2] | b[3] << 8); s->p = b[4];
    s->a = (uint16_t)(b[5] | b[6] << 8); s->x = (uint16_t)(b[7] | b[8] << 8); s->y = (uint16_t)(b[9] | b[10] << 8);
    s->dbr = b[11]; s->d = (uint16_t)(b[12] | b[13] << 8); s->pbr = b[14]; s->e = b[15];
    s->n = b[16] | b[17] << 8;
    if (fseek(f, -1, SEEK_CUR)) return 0;
    if (s->n > 4096) return 0;
    for (int i = 0; i < s->n; i++) {
        uint8_t e[5];
        if (fread(e, 1, 5, f) != 5) return 0;
        s->ra[i] = (uint32_t)(e[0] | e[1] << 8 | e[2] << 16 | e[3] << 24); s->rv[i] = e[4];
    }
    return 1;
}

int main(int argc, char **argv) {
    FILE *f = fopen(argc > 1 ? argv[1] : "tests.bin", "rb");
    if (!f) { perror("tests"); return 2; }
    mem = (uint8_t *)calloc(1 << 24, 1);
    int total = 0, bad = 0, badop[512] = {0};
    for (;;) {
        uint8_t h[2];
        if (fread(h, 1, 2, f) != 2) break;
        int ncyc = h[0] | h[1] << 8;
        static st i, e;
        if (!rd_state(f, &i) || !rd_state(f, &e)) { printf("bad file\n"); break; }
        w65 z;
        memset(&z, 0, sizeof z);
        z.read = rd; z.write = wr; z.userdata = &z; z.ioclk = 1;
        z.pc = i.pc; z.s = i.s; z.p = i.p; z.a = i.a; z.x = i.x; z.y = i.y; z.dbr = i.dbr; z.d = i.d; z.pbr = i.pbr; z.e = i.e;
        if (z.e) z.s = (uint16_t)(0x100 | (z.s & 0xFF));
        for (int k = 0; k < i.n; k++) mem[i.ra[k]] = i.rv[k];
        int code = mem[(uint32_t)i.pbr << 16 | i.pc] | i.e << 8;
        do w65_exec(&z); while (((code & 0xFF) == 0x44 || (code & 0xFF) == 0x54) && z.cyc < (unsigned long)ncyc);
        int ok = z.pc == e.pc && z.s == e.s && z.p == e.p && z.a == e.a && z.x == e.x && z.y == e.y && z.dbr == e.dbr &&
                 z.d == e.d && z.pbr == e.pbr && z.e == e.e;
        int memok = 1;
        for (int k = 0; k < e.n; k++) if (mem[e.ra[k]] != e.rv[k]) memok = 0;
        int cycok = z.cyc == (unsigned long)ncyc;
        total++;
        if (!ok || !memok || !cycok) {
            if (badop[code]++ < 2)
                printf("%02X%s p=%02X: pc %02X:%04X/%02X:%04X a %04X/%04X x %04X/%04X y %04X/%04X s %04X/%04X p %02X/%02X d %04X/%04X dbr %02X/%02X e %d/%d mem %s cyc %lu/%d\n",
                       code & 0xFF, code >> 8 ? ".e" : ".n", i.p, z.pbr, z.pc, e.pbr, e.pc, z.a, e.a, z.x, e.x, z.y, e.y, z.s, e.s,
                       z.p, e.p, z.d, e.d, z.dbr, e.dbr, z.e, e.e, memok ? "ok" : "BAD", z.cyc, ncyc);
            bad++;
        }
        for (int k = 0; k < i.n; k++) mem[i.ra[k]] = 0;
        for (int k = 0; k < e.n; k++) mem[e.ra[k]] = 0;
    }
    int ops = 0;
    for (int c = 0; c < 512; c++) ops += badop[c] != 0;
    printf("%d tests, %d failed (%d opcode/mode files)\n", total, bad, ops);
    return bad != 0;
}
