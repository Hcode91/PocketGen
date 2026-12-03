// Checks the PocketGen 6502 core against Tom Harte's SingleStepTests
// (github.com/SingleStepTests/65x02), converted by convert.py.
// NES CPUs have no decimal mode, so ADC/SBC cases with D set are skipped.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/m6502/m6502.h"

static uint8_t mem[65536];
static uint8_t rd(void *u, uint16_t a) { (void)u; return mem[a]; }
static void wr(void *u, uint16_t a, uint8_t v) { (void)u; mem[a] = v; }

int main(int argc, char **argv) {
    FILE *f = fopen(argc > 1 ? argv[1] : "tests.txt", "r");
    if (!f) { perror("tests"); return 2; }
    static char line[1 << 16];
    long total = 0, fail = 0, skipped = 0;
    int failed_ops[256] = {0};
    while (fgets(line, sizeof line, f)) {
        int ipc, is, ia, ix, iy, ip, fpc, fs, fa, fx, fy, fp, ncyc;
        sscanf(line, "T %d %d %d %d %d %d %d %d %d %d %d %d %d", &ipc, &is, &ia, &ix, &iy, &ip,
               &fpc, &fs, &fa, &fx, &fy, &fp, &ncyc);
        static int ia_[64], iv_[64], fa_[64], fv_[64];
        int ni = 0, nf = 0;
        if (!fgets(line, sizeof line, f)) break;
        for (char *p = line + 2; *p && *p != '\n';) { ia_[ni] = (int)strtol(p, &p, 10); iv_[ni++] = (int)strtol(p, &p, 10); while (*p == ' ') p++; }
        if (!fgets(line, sizeof line, f)) break;
        for (char *p = line + 2; *p && *p != '\n';) { fa_[nf] = (int)strtol(p, &p, 10); fv_[nf++] = (int)strtol(p, &p, 10); while (*p == ' ') p++; }
        for (int i = 0; i < ni; i++) mem[ia_[i]] = (uint8_t)iv_[i];
        uint8_t op = mem[ipc];
        int decimal = (ip & 0x08) && (op == 0x69 || op == 0x65 || op == 0x75 || op == 0x6D || op == 0x7D ||
                                      op == 0x79 || op == 0x61 || op == 0x71 || op == 0xE9 || op == 0xE5 ||
                                      op == 0xF5 || op == 0xED || op == 0xFD || op == 0xF9 || op == 0xE1 || op == 0xF1);
        if (decimal) { skipped++; continue; }
        m6502 z = {0};
        z.read_byte = rd; z.write_byte = wr;
        z.pc = (uint16_t)ipc; z.s = (uint8_t)is; z.a = (uint8_t)ia; z.x = (uint8_t)ix; z.y = (uint8_t)iy; z.p = (uint8_t)ip;
        m6502_step(&z);
        int bad = z.pc != fpc || z.s != fs || z.a != fa || z.x != fx || z.y != fy ||
                  (z.p & 0xCF) != (fp & 0xCF) || (int)z.cyc != ncyc;
        for (int i = 0; i < nf; i++) if (mem[fa_[i]] != fv_[i]) bad = 1;
        total++;
        if (bad) {
            if (!failed_ops[op]++) printf("FAIL op %02X: pc %04X/%04X a %02X/%02X x %02X/%02X y %02X/%02X s %02X/%02X p %02X/%02X cyc %lu/%d\n",
                op, z.pc, fpc, z.a, fa, z.x, fx, z.y, fy, z.s, fs, z.p, fp, z.cyc, ncyc);
            fail++;
        }
    }
    printf("%ld tests, %ld failures, %ld decimal-mode cases skipped\n", total, fail, skipped);
    return fail ? 1 : 0;
}
