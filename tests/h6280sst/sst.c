// Runs converted 65C02 SingleStepTests against h6280_exec (shared opcodes).
// Logical = physical except that the zero page and stack live at $2000.
#include <stdio.h>
#include <string.h>
#include "../../app/src/main/cpp/h6280/h6280.h"

static uint8_t mem[0x10000];
static uint16_t to_phys(uint16_t a) { return a < 0x200 ? (uint16_t)(0x2000 + a) : a; }
static uint8_t rd(void *u, uint32_t a) { (void)u; return mem[a & 0xFFFF]; }
static void wr(void *u, uint32_t a, uint8_t v) { (void)u; mem[a & 0xFFFF] = v; }

typedef struct { uint16_t pc; uint8_t s, a, x, y, p; uint16_t n; uint16_t addr[64]; uint8_t val[64]; } state;
static int rs(FILE *f, state *s) {
    if (fread(&s->pc, 2, 1, f) != 1) return 0;
    fread(&s->s, 1, 1, f); fread(&s->a, 1, 1, f); fread(&s->x, 1, 1, f); fread(&s->y, 1, 1, f); fread(&s->p, 1, 1, f);
    fread(&s->n, 2, 1, f);
    for (int i = 0; i < s->n; i++) { fread(&s->addr[i], 2, 1, f); fread(&s->val[i], 1, 1, f); }
    return 1;
}

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    long count = 0, fails = 0;
    int shown[256] = {0};
    uint8_t code;
    while (fread(&code, 1, 1, f) == 1) {
        state in, out;
        rs(f, &in); rs(f, &out);
        // code bytes are at the PC: keep them at their logical address (not relocated)
        for (int i = 0; i < in.n; i++) mem[to_phys(in.addr[i])] = in.val[i];
        h6280 z;
        memset(&z, 0, sizeof z);
        z.read = rd; z.write = wr;
        for (int i = 0; i < 8; i++) z.mpr[i] = (uint8_t)i;
        z.speed = 1;
        z.pc = in.pc; z.s = in.s; z.a = in.a; z.x = in.x; z.y = in.y;
        z.p = (uint8_t)(in.p & ~HF_T);
        h6280_exec(&z);
        int bad = z.pc != out.pc || z.s != out.s || z.a != out.a || z.x != out.x || z.y != out.y ||
                  ((z.p ^ out.p) & ~(HF_T | HF_B));
        for (int i = 0; i < out.n; i++) if (mem[to_phys(out.addr[i])] != out.val[i]) bad = 1;
        if (bad) {
            fails++;
            if (shown[code]++ < 2)
                printf("FAIL %02X: pc %04X/%04X s %02X/%02X a %02X/%02X x %02X/%02X y %02X/%02X p %02X/%02X\n", code, z.pc, out.pc,
                       z.s, out.s, z.a, out.a, z.x, out.x, z.y, out.y, z.p, out.p);
        }
        count++;
        for (int i = 0; i < in.n; i++) mem[to_phys(in.addr[i])] = 0;
        for (int i = 0; i < out.n; i++) mem[to_phys(out.addr[i])] = 0;
    }
    for (int i = 0; i < 256; i++) if (shown[i]) printf("%02X:%d ", i, shown[i]);
    printf("\n%ld tests, %ld failures\n", count, fails);
    return 0;
}
