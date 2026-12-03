// Host smoke test for the Appoooh board: runs a small hand-written Z80
// program (not the game) through the recompiled path and through the plain
// interpreter, checks both produce identical frames and audio, and writes the
// last frame to frame.ppm for a visual check.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../app/src/main/cpp/board/appoooh.h"

static const uint8_t program[] = {
    // 0000: ld sp,0xE800 ; ld a,0x01 ; out (4),a  (NMI on, bank 0)
    0x31, 0x00, 0xE8, 0x3E, 0x01, 0xD3, 0x04,
    // fill background video RAM F820..FBFF with 0,1,2,...
    0x21, 0x20, 0xF8, 0x01, 0xE0, 0x03, 0xAF,       // ld hl,F820 ; ld bc,03E0 ; xor a
    0x77, 0x23, 0x3C, 0x0B, 0x57, 0x78, 0xB1, 0x7A, 0x20, 0xF7, // loop: ld (hl),a; inc hl; inc a; dec bc; ld d,a; ld a,b; or c; ld a,d; jr nz,loop
    // colour RAM FC20..: colour 3, every other tile flipped
    0x21, 0x20, 0xFC, 0x01, 0xE0, 0x03,
    0x3E, 0x03, 0x77, 0x23, 0x3E, 0x13, 0x77, 0x23, 0x0B, 0x0B, 0x78, 0xB1, 0x20, 0xF2,
    // sound: chip 0 tone 0 period 0x0FE, volume 2
    0x3E, 0x8E, 0xD3, 0x00, 0x3E, 0x0F, 0xD3, 0x00, 0x3E, 0x92, 0xD3, 0x00,
    // ADPCM sample 0
    0x3E, 0x00, 0xD3, 0x03,
    // idle: halt ; jr idle
    0x76, 0x18, 0xFD,
};

static const uint8_t nmi[] = {
    // 0066: push af ; ld a,(E000) ; inc a ; ld (E000),a ; ld (F803),a (sprite x)
    0xF5, 0x3A, 0x00, 0xE0, 0x3C, 0x32, 0x00, 0xE0, 0x32, 0x03, 0xF8,
    // sprite 0: y=0x80, code 4, colour 5
    0x3E, 0x80, 0x32, 0x00, 0xF8, 0x3E, 0x10, 0x32, 0x01, 0xF8, 0x3E, 0x05, 0x32, 0x02, 0xF8,
    // pop af ; retn
    0xF1, 0xED, 0x45,
};

static void setup(appoooh *a) {
    memset(a->cpu, 0, sizeof a->cpu);
    memcpy(a->cpu, program, sizeof program);
    memcpy(a->cpu + 0x66, nmi, sizeof nmi);
    for (int i = 0; i < 0xC000; i++) {
        a->gfx1[i] = (uint8_t)(i * 7 + (i >> 5));
        a->gfx2[i] = (uint8_t)((i & 8) ? 0xAA : 0x55) ^ (uint8_t)(i >> 9);
    }
    for (int i = 0; i < 0x20; i++) a->proms[i] = (uint8_t)(i * 37 + 5);
    for (int i = 0x20; i < 0x220; i++) a->proms[i] = (uint8_t)(i & 0x0f);
    for (int i = 0; i < 0x10000; i++) a->adpcm[i] = (uint8_t)((i % 97) == 96 ? 0x70 : (i * 13));
    appoooh_reset(a);
}

int main(void) {
    appoooh *n = appoooh_create(), *r = appoooh_create();
    setup(n);
    setup(r);
    int ok = appoooh_recompile(n, NULL, 0, 0);
    printf("%s\n", n->status);
    if (!ok) return 1;
    static uint32_t pn[APPOOOH_W * APPOOOH_H], pr[APPOOOH_W * APPOOOH_H];
    static int16_t an[APPOOOH_SAMPLES_PER_FRAME], ar[APPOOOH_SAMPLES_PER_FRAME];
    int diffs = 0, nonzero_audio = 0;
    for (int f = 0; f < 180; f++) {
        appoooh_run_frame(n, pn, an);
        appoooh_run_frame(r, pr, ar);
        if (memcmp(pn, pr, sizeof pn) || memcmp(an, ar, sizeof an) || memcmp(n->ram, r->ram, sizeof n->ram) ||
            n->cpu_state.cyc != r->cpu_state.cyc || n->cpu_state.pc != r->cpu_state.pc) {
            if (!diffs) printf("first difference at frame %d: video %d audio %d ram %d cyc %lu/%lu pc %04X/%04X\n", f,
                               memcmp(pn, pr, sizeof pn) != 0, memcmp(an, ar, sizeof an) != 0,
                               memcmp(n->ram, r->ram, sizeof n->ram) != 0, n->cpu_state.cyc, r->cpu_state.cyc,
                               n->cpu_state.pc, r->cpu_state.pc);
            diffs++;
        }
        for (int i = 0; i < APPOOOH_SAMPLES_PER_FRAME; i++) if (an[i]) nonzero_audio++;
    }
    printf("frames differing: %d, audio samples non-zero: %d, NMI count: %d, interpreter steps: %lu\n",
           diffs, nonzero_audio, n->ram[0], n->interp_steps);
    FILE *f = fopen("frame.ppm", "wb");
    fprintf(f, "P6 %d %d 255\n", APPOOOH_W, APPOOOH_H);
    for (int i = 0; i < APPOOOH_W * APPOOOH_H; i++) {
        uint8_t px[3] = {(uint8_t)(pn[i] >> 16), (uint8_t)(pn[i] >> 8), (uint8_t)pn[i]};
        fwrite(px, 1, 3, f);
    }
    fclose(f);
    appoooh_destroy(n);
    appoooh_destroy(r);
    return diffs ? 1 : 0;
}
