// Runs the converted 8088 SingleStepTests against x86_exec.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../app/src/main/cpp/x86/x86.h"

static uint8_t mem[1 << 20];
static uint8_t io_in(x86 *z, uint16_t p) { (void)z; (void)p; return 0xFF; }
static void io_out(x86 *z, uint16_t p, uint8_t v) { (void)z; (void)p; (void)v; }

static void set_regs(x86 *z, const uint16_t *r) {
    z->r[AX] = r[0]; z->r[BX] = r[1]; z->r[CX] = r[2]; z->r[DX] = r[3];
    z->sreg[CS] = r[4]; z->sreg[SS] = r[5]; z->sreg[DS] = r[6]; z->sreg[ES] = r[7];
    z->r[SP] = r[8]; z->r[BP] = r[9]; z->r[SI] = r[10]; z->r[DI] = r[11];
    z->ip = r[12]; z->flags = r[13];
}
static void get_regs(const x86 *z, uint16_t *r) {
    r[0] = z->r[AX]; r[1] = z->r[BX]; r[2] = z->r[CX]; r[3] = z->r[DX];
    r[4] = z->sreg[CS]; r[5] = z->sreg[SS]; r[6] = z->sreg[DS]; r[7] = z->sreg[ES];
    r[8] = z->r[SP]; r[9] = z->r[BP]; r[10] = z->r[SI]; r[11] = z->r[DI];
    r[12] = z->ip; r[13] = z->flags;
}
static const char *names[14] = {"ax","bx","cx","dx","cs","ss","ds","es","sp","bp","si","di","ip","flags"};

int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 1;
    long fails = 0, count = 0;
    int shown = 0;
    char lastfail[64] = "";
    for (;;) {
        uint16_t mask; uint8_t nl; char name[64];
        if (fread(&mask, 2, 1, f) != 1) break;
        fread(&nl, 1, 1, f); fread(name, 1, nl, f); name[nl] = 0;
        uint16_t r0[14], r1[14]; uint32_t n;
        fread(r0, 2, 14, f);
        fread(&n, 4, 1, f);
        static uint32_t ia[4096]; static uint8_t iv[4096];
        for (uint32_t i = 0; i < n; i++) { fread(&ia[i], 4, 1, f); fread(&iv[i], 1, 1, f); }
        fread(r1, 2, 14, f);
        uint32_t m; fread(&m, 4, 1, f);
        static uint32_t fa[4096]; static uint8_t fv[4096];
        for (uint32_t i = 0; i < m; i++) { fread(&fa[i], 4, 1, f); fread(&fv[i], 1, 1, f); }
        for (uint32_t i = 0; i < n; i++) mem[ia[i]] = iv[i];
        x86 z; memset(&z, 0, sizeof z);
        z.mem = mem; z.port_in = io_in; z.port_out = io_out;
        set_regs(&z, r0);
        x86_exec(&z);
        uint16_t got[14]; get_regs(&z, got);
        int bad = 0;
        for (int i = 0; i < 14; i++) {
            uint16_t a = got[i], b = r1[i];
            if (i == 13) { a &= mask; b &= mask; }
            if (a != b) { bad = 1; if (shown < 100000 && strcmp(lastfail, name)) printf("%s: %s got %04X want %04X\n", name, names[i], got[i], r1[i]); }
        }
        for (uint32_t i = 0; i < m; i++)
            if (mem[fa[i]] != fv[i]) { bad = 1; if (shown < 100000 && strcmp(lastfail, name)) printf("%s: mem %05X got %02X want %02X\n", name, fa[i], mem[fa[i]], fv[i]); }
        if (bad) { fails++; if (strcmp(lastfail, name)) shown++; snprintf(lastfail, sizeof lastfail, "%s", name); }
        count++;
        for (uint32_t i = 0; i < n; i++) mem[ia[i]] = 0;
        for (uint32_t i = 0; i < m; i++) mem[fa[i]] = 0;
    }
    printf("%ld tests, %ld failures\n", count, fails);
    return fails != 0;
}
