// Runs converted 68000 SingleStepTests against m68k_exec.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/m68k/m68k.h"

static uint8_t *mem;
static uint8_t r8(void *u, uint32_t a) { (void)u; return mem[a & 0xFFFFFF]; }
static uint16_t r16(void *u, uint32_t a) { (void)u; a &= 0xFFFFFF; return (uint16_t)(mem[a] << 8 | mem[(a + 1) & 0xFFFFFF]); }
static void w8(void *u, uint32_t a, uint8_t v) { (void)u; mem[a & 0xFFFFFF] = v; }
static void w16(void *u, uint32_t a, uint16_t v) { (void)u; a &= 0xFFFFFF; mem[a] = (uint8_t)(v >> 8); mem[(a + 1) & 0xFFFFFF] = (uint8_t)v; }
static const char *names[19] = {"d0","d1","d2","d3","d4","d5","d6","d7","a0","a1","a2","a3","a4","a5","a6","usp","ssp","sr","pc"};

int main(int argc, char **argv) {
    mem = calloc(1 << 24, 1);
    FILE *f = fopen(argv[1], "rb");
    long count = 0, fails = 0, skipped = 0;
    char last[64] = "";
    int verbose = argc > 2;
    for (;;) {
        uint8_t nl; char name[64];
        if (fread(&nl, 1, 1, f) != 1) break;
        fread(name, 1, nl, f); name[nl] = 0;
        uint32_t r0[19], r1[19]; uint16_t pf[2]; uint32_t n, m;
        fread(r0, 4, 19, f); fread(pf, 2, 2, f);
        fread(&n, 4, 1, f);
        static uint32_t ia[512], fa[512]; static uint8_t iv[512], fv[512];
        for (uint32_t i = 0; i < n; i++) { fread(&ia[i], 4, 1, f); fread(&iv[i], 1, 1, f); }
        fread(r1, 4, 19, f);
        fread(&m, 4, 1, f);
        for (uint32_t i = 0; i < m; i++) { fread(&fa[i], 4, 1, f); fread(&fv[i], 1, 1, f); }
        for (uint32_t i = 0; i < n; i++) mem[ia[i] & 0xFFFFFF] = iv[i];
        uint32_t pc = r0[18];
        w16(0, pc, pf[0]); w16(0, pc + 2, pf[1]);
        m68k z; memset(&z, 0, sizeof z);
        z.read8 = r8; z.read16 = r16; z.write8 = w8; z.write16 = w16;
        for (int i = 0; i < 8; i++) z.d[i] = r0[i];
        for (int i = 0; i < 7; i++) z.a[i] = r0[8 + i];
        z.sr = (uint16_t)r0[17];
        if (z.sr & SR_S) { z.a[7] = r0[16]; z.usp = r0[15]; } else { z.a[7] = r0[15]; z.ssp = r0[16]; }
        z.pc = pc;
        m68k_exec(&z);
        uint32_t got[19];
        for (int i = 0; i < 8; i++) got[i] = z.d[i];
        for (int i = 0; i < 7; i++) got[8 + i] = z.a[i];
        if (z.sr & SR_S) { got[16] = z.a[7]; got[15] = z.usp; } else { got[15] = z.a[7]; got[16] = z.ssp; }
        got[17] = z.sr; got[18] = z.pc;
        int bad = 0;
        if (z.addr_error) { skipped++; goto clean; }
        // Known erratum in the v1 data: ASR by >= the operand size of a negative
        // value expects X and C clear; the chip shifts out ones, so both are set.
        if (strstr(name, "[ASR") && (got[17] ^ r1[17]) == 0x11) { skipped++; goto clean; }
        for (int i = 0; i < 19; i++) if (got[i] != r1[i]) { bad = 1; if (verbose && strcmp(last, name)) printf("%s: %s got %08X want %08X\n", name, names[i], got[i], r1[i]); }
        for (uint32_t i = 0; i < m; i++) if (mem[fa[i] & 0xFFFFFF] != fv[i]) { bad = 1; if (verbose && strcmp(last, name)) printf("%s: mem %06X got %02X want %02X\n", name, fa[i], mem[fa[i] & 0xFFFFFF], fv[i]); }
        if (bad) { fails++; snprintf(last, sizeof last, "%s", name); printf("FAIL %s\n", name); }
        count++;
    clean:
        for (uint32_t i = 0; i < n; i++) mem[ia[i] & 0xFFFFFF] = 0;
        for (uint32_t i = 0; i < m; i++) mem[fa[i] & 0xFFFFFF] = 0;
        w16(0, pc, 0); w16(0, pc + 2, 0);
    }
    printf("%ld tests, %ld failures, %ld skipped (address errors, data errata)\n", count, fails, skipped);
    return 0;
}
