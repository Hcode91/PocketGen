// Runs the SM83 SingleStepTests (converted by convert.py) against the
// interpreter: registers, IME, memory and cycle count after each instruction.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/sm83/sm83.h"

static uint8_t mem[65536];
static uint8_t rd(void *u, uint16_t a) { (void)u; return mem[a]; }
static void wr(void *u, uint16_t a, uint8_t v) { (void)u; mem[a] = v; }

typedef struct { uint16_t pc, sp; uint8_t r[8], ime, ie; int n; uint16_t ra[64]; uint8_t rv[64]; } st;

static int rd_state(FILE *f, st *s) {
    uint8_t b[16];
    if (fread(b, 1, 16, f) != 16) return 0;
    s->pc = (uint16_t)(b[0] | b[1] << 8); s->sp = (uint16_t)(b[2] | b[3] << 8);
    memcpy(s->r, b + 4, 8); s->ime = b[12]; s->ie = b[13];
    s->n = b[14] | b[15] << 8;
    for (int i = 0; i < s->n; i++) { uint8_t e[3]; if (fread(e, 1, 3, f) != 3) return 0; s->ra[i] = (uint16_t)(e[0] | e[1] << 8); s->rv[i] = e[2]; }
    return 1;
}

int main(int argc, char **argv) {
    FILE *f = fopen(argc > 1 ? argv[1] : "tests.bin", "rb");
    if (!f) { perror("tests"); return 2; }
    int total = 0, bad = 0, badop[512] = {0};
    for (;;) {
        uint8_t h[3];
        if (fread(h, 1, 3, f) != 3) break;
        int code = h[0] | h[1] << 8, ncyc = h[2];
        st i, e;
        if (!rd_state(f, &i) || !rd_state(f, &e)) break;
        sm83 z;
        memset(&z, 0, sizeof z);
        z.read = rd; z.write = wr;
        z.pc = i.pc; z.sp = i.sp;
        z.a = i.r[0]; z.f = i.r[1]; z.b = i.r[2]; z.c = i.r[3]; z.d = i.r[4]; z.e = i.r[5]; z.h = i.r[6]; z.l = i.r[7];
        z.ime = i.ime; z.ie = i.ie;
        for (int k = 0; k < i.n; k++) mem[i.ra[k]] = i.rv[k];
        sm83_exec(&z);
        int ok = z.pc == e.pc && z.sp == e.sp && z.a == e.r[0] && z.f == e.r[1] && z.b == e.r[2] && z.c == e.r[3] &&
                 z.d == e.r[4] && z.e == e.r[5] && z.h == e.r[6] && z.l == e.r[7] && z.ime == e.ime && z.cyc == (unsigned long)ncyc * 4;
        for (int k = 0; k < e.n; k++) if (mem[e.ra[k]] != e.rv[k]) ok = 0;
        total++;
        if (!ok) {
            if (!badop[code]++ ) printf("%03X: pc %04X/%04X af %02X%02X/%02X%02X bc %02X%02X/%02X%02X hl %02X%02X/%02X%02X sp %04X/%04X ime %d/%d cyc %lu/%d\n",
                code, z.pc, e.pc, z.a, z.f, e.r[0], e.r[1], z.b, z.c, e.r[2], e.r[3], z.h, z.l, e.r[6], e.r[7], z.sp, e.sp, z.ime, e.ime, z.cyc, ncyc * 4);
            bad++;
        }
        for (int k = 0; k < i.n; k++) mem[i.ra[k]] = 0;
        for (int k = 0; k < e.n; k++) mem[e.ra[k]] = 0;
    }
    int ops = 0;
    for (int c = 0; c < 512; c++) ops += badop[c] != 0;
    printf("%d tests, %d failed (%d opcodes)\n", total, bad, ops);
    return bad != 0;
}
