// Runs the SPC700 SingleStepTests (converted by convert.py) against the
// interpreter: registers, memory and cycle count after each instruction.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/board/spc700.h"

static uint8_t mem[65536];
static uint8_t rd(void *u, uint16_t a) { (void)u; return mem[a]; }
static void wr(void *u, uint16_t a, uint8_t v) { (void)u; mem[a] = v; }

typedef struct { uint16_t pc; uint8_t a, x, y, sp, psw; int n; uint16_t ra[256]; uint8_t rv[256]; } st;

static int rd_state(FILE *f, st *s) {
    uint8_t b[9];
    if (fread(b, 1, 9, f) != 9) return 0;
    s->pc = (uint16_t)(b[0] | b[1] << 8); s->a = b[2]; s->x = b[3]; s->y = b[4]; s->sp = b[5]; s->psw = b[6];
    s->n = b[7] | b[8] << 8;
    if (s->n > 256) return 0;
    for (int i = 0; i < s->n; i++) { uint8_t e[3]; if (fread(e, 1, 3, f) != 3) return 0; s->ra[i] = (uint16_t)(e[0] | e[1] << 8); s->rv[i] = e[2]; }
    return 1;
}

int main(int argc, char **argv) {
    FILE *f = fopen(argc > 1 ? argv[1] : "tests.bin", "rb");
    if (!f) { perror("tests"); return 2; }
    int total = 0, bad = 0, badop[256] = {0};
    for (;;) {
        uint8_t h[3];
        if (fread(h, 1, 3, f) != 3) break;
        int code = h[0], ncyc = h[1] | h[2] << 8;
        static st i, e;
        if (!rd_state(f, &i) || !rd_state(f, &e)) { printf("bad file\n"); break; }
        spc700 s;
        memset(&s, 0, sizeof s);
        s.read = rd; s.write = wr;
        s.pc = i.pc; s.a = i.a; s.x = i.x; s.y = i.y; s.sp = i.sp; s.psw = i.psw;
        for (int k = 0; k < i.n; k++) mem[i.ra[k]] = i.rv[k];
        int cyc = spc700_exec(&s);
        int ok = s.pc == e.pc && s.a == e.a && s.x == e.x && s.y == e.y && s.sp == e.sp && s.psw == e.psw;
        int memok = 1;
        for (int k = 0; k < e.n; k++) if (mem[e.ra[k]] != e.rv[k]) memok = 0;
        total++;
        if (!ok || !memok || cyc != ncyc) {
            if (badop[code]++ < 2)
                printf("%02X: pc %04X/%04X a %02X/%02X x %02X/%02X y %02X/%02X sp %02X/%02X psw %02X/%02X (was %02X) mem %s cyc %d/%d\n",
                       code, s.pc, e.pc, s.a, e.a, s.x, e.x, s.y, e.y, s.sp, e.sp, s.psw, e.psw, i.psw, memok ? "ok" : "BAD", cyc, ncyc);
            bad++;
        }
        for (int k = 0; k < i.n; k++) mem[i.ra[k]] = 0;
        for (int k = 0; k < e.n; k++) mem[e.ra[k]] = 0;
    }
    int ops = 0;
    for (int c = 0; c < 256; c++) ops += badop[c] != 0;
    printf("%d tests, %d failed (%d opcodes)\n", total, bad, ops);
    return bad != 0;
}
