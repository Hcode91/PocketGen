// Amiga 500 board. See amiga.h.
#define _POSIX_C_SOURCE 200809L
#include "amiga.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../m68k/m68k.h"
#include "../recomp/m68krecomp.h"

extern const char pg_m68krt_text[];

#define CPU_HZ 7093790.0
#define LINE_CYCLES 454            // 227 colour clocks
#define LINES 313                  // PAL long frames
#define FRAME_CYCLES (LINE_CYCLES * LINES)
#define CHIP_MASK 0x7FFFF
#define DISPLAY_TOP 0x2C
#define DISPLAY_LEFT 0x81          // lores pixel at the left edge of the picture
#define WORD_CYCLES 227            // one MFM word at 2 us a bit
#define TRAP_BASE 0xF80000u        // host services: library * 0x1000 + LVO / 6 * 4
#define TRAP_END 0xF84000u
#define STUB_BASE 0xF90000u        // small 68000 routines (interrupt stubs)

enum { LIB_EXEC, LIB_GFX, LIB_DOS, LIB_OTHER };
#define EXEC_BASE 0x676u
#define BOOT_IOREQ 0x900u
#define BOOT_TASK 0x940u
#define GFX_BASE 0x1400u
#define DOS_BASE 0x1900u
#define SYS_COPPER 0x1A00u
#define BOOT_BLOCK 0x3000u

static void logf_(amiga *a, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void logf_(amiga *a, const char *fmt, ...) {
    size_t n = strlen(a->log);
    if (n > sizeof a->log - 200) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a->log + n, sizeof a->log - n, fmt, ap);
    va_end(ap);
}

static void update_irq(amiga *a);
static void custom_write(amiga *a, uint32_t reg, uint16_t v);
static uint16_t custom_read(amiga *a, uint32_t reg);
static void audio_catch_up(amiga *a);

// ---------------------------------------------------------------------------
// Memory. Every write that can land on code goes through mark(): the
// recompiled code watches the bytes it was made from.

static inline void mark(amiga *a, uint32_t addr) {
    if (a->cpu.codemap_on && (a->codemap[addr >> 3] >> (addr & 7) & 1)) {
        a->dirtymap[addr >> 3] |= (uint8_t)(1 << (addr & 7));
        a->cpu.dirty_count++;
    }
}

static inline uint16_t chip_r16(amiga *a, uint32_t p) {
    p &= CHIP_MASK & ~1u;
    return (uint16_t)(a->chip[p] << 8 | a->chip[p + 1]);
}
static inline void chip_w16(amiga *a, uint32_t p, uint16_t v) {
    p &= CHIP_MASK & ~1u;
    if (a->chip[p] != (uint8_t)(v >> 8)) { mark(a, p); a->chip[p] = (uint8_t)(v >> 8); }
    if (a->chip[p + 1] != (uint8_t)v) { mark(a, p + 1); a->chip[p + 1] = (uint8_t)v; }
}

// The 24-bit address map, as linear "code space" for the recompiler: chip RAM
// at 0, slow RAM at C00000.
static inline uint8_t *ram_at(amiga *a, uint32_t addr) {
    addr &= 0xFFFFFF;
    if (addr < 0x200000) return a->chip + (addr & CHIP_MASK);
    if (addr >= 0xC00000 && addr < 0xC00000 + AMIGA_SLOW) return a->slow + (addr - 0xC00000);
    return NULL;
}

// Our "ROM": trap points and stubs.
static uint16_t rom_r16(amiga *a, uint32_t addr) {
    (void)a;
    if (addr >= STUB_BASE && addr < STUB_BASE + 0x100) {
        // interrupt stubs, 16 bytes each, levels 1-7 then "rte" for the rest:
        //   tst.b $bfed01 / tst.b $bfdd00 (levels 2 and 6), move.w #bits,$dff09c, rte
        static const uint16_t bits[8] = {0, 0x0007, 0x0008, 0x0070, 0x0780, 0x1800, 0x2000, 0};
        int lvl = (int)((addr - STUB_BASE) >> 4), w = (int)((addr - STUB_BASE) & 15) >> 1;
        if (lvl == 0 || lvl == 7 || lvl > 7) return w == 0 ? 0x4E73 : 0x4E71;
        uint16_t code[8];
        int n = 0;
        if (lvl == 2) { code[n++] = 0x4A39; code[n++] = 0x00BF; code[n++] = 0xED01; }
        else if (lvl == 6) { code[n++] = 0x4A39; code[n++] = 0x00BF; code[n++] = 0xDD00; }
        code[n++] = 0x33FC; code[n++] = bits[lvl]; code[n++] = 0x00DF; code[n++] = 0xF09C;
        code[n++] = 0x4E73;
        while (n < 8) code[n++] = 0x4E71;
        return code[w];
    }
    return 0x4E71;  // trap points: never run (the host takes them first)
}

static uint8_t cia_read(amiga *a, int which, int reg);
static void cia_write(amiga *a, int which, int reg, uint8_t v);

static uint8_t bus_read8(amiga *a, uint32_t addr) {
    addr &= 0xFFFFFF;
    uint8_t *m = ram_at(a, addr);
    if (m) return *m;
    if ((addr & 0xFFF000) == 0xBFE000) return (addr & 1) ? cia_read(a, 0, (addr >> 8) & 15) : 0xFF;
    if ((addr & 0xFFF000) == 0xBFD000) return (addr & 1) ? 0xFF : cia_read(a, 1, (addr >> 8) & 15);
    if ((addr & 0xFFF000) == 0xDFF000) { uint16_t v = custom_read(a, addr & 0x1FE); return (addr & 1) ? (uint8_t)v : (uint8_t)(v >> 8); }
    if (addr >= 0xF80000) { uint16_t v = rom_r16(a, addr & ~1u); return (addr & 1) ? (uint8_t)v : (uint8_t)(v >> 8); }
    return 0;
}
static uint16_t bus_read16(amiga *a, uint32_t addr) {
    addr &= 0xFFFFFE;
    uint8_t *m = ram_at(a, addr);
    if (m) return (uint16_t)(m[0] << 8 | m[1]);
    if ((addr & 0xFFF000) == 0xDFF000) return custom_read(a, addr & 0x1FE);
    if (addr >= 0xF80000) return rom_r16(a, addr);
    return (uint16_t)(bus_read8(a, addr) << 8 | bus_read8(a, addr + 1));
}
static void bus_write8(amiga *a, uint32_t addr, uint8_t v) {
    addr &= 0xFFFFFF;
    uint8_t *m = ram_at(a, addr);
    if (m) {
        uint32_t lin = addr < 0x200000 ? (addr & CHIP_MASK) : addr;
        if (*m != v) { mark(a, lin); *m = v; }
        return;
    }
    if ((addr & 0xFFF000) == 0xBFE000) { if (addr & 1) cia_write(a, 0, (addr >> 8) & 15, v); return; }
    if ((addr & 0xFFF000) == 0xBFD000) { if (!(addr & 1)) cia_write(a, 1, (addr >> 8) & 15, v); return; }
    if ((addr & 0xFFF000) == 0xDFF000) { custom_write(a, addr & 0x1FE, (uint16_t)(v << 8 | v)); return; }
}
static void bus_write16(amiga *a, uint32_t addr, uint16_t v) {
    addr &= 0xFFFFFE;
    uint8_t *m = ram_at(a, addr);
    if (m) {
        uint32_t lin = addr < 0x200000 ? (addr & CHIP_MASK) : addr;
        if (m[0] != (uint8_t)(v >> 8)) { mark(a, lin); m[0] = (uint8_t)(v >> 8); }
        if (m[1] != (uint8_t)v) { mark(a, lin + 1); m[1] = (uint8_t)v; }
        return;
    }
    if ((addr & 0xFFF000) == 0xDFF000) { custom_write(a, addr & 0x1FE, v); return; }
    bus_write8(a, addr, (uint8_t)(v >> 8));
    bus_write8(a, addr + 1, (uint8_t)v);
}

static uint8_t cpu_read8(void *u, uint32_t a) { return bus_read8((amiga *)u, a); }
static uint16_t cpu_read16(void *u, uint32_t a) { return bus_read16((amiga *)u, a); }
static void cpu_write8(void *u, uint32_t a, uint8_t v) { bus_write8((amiga *)u, a, v); }
static void cpu_write16(void *u, uint32_t a, uint16_t v) { bus_write16((amiga *)u, a, v); }

static uint32_t brd32(amiga *a, uint32_t addr) { return (uint32_t)bus_read16(a, addr) << 16 | bus_read16(a, addr + 2); }
static void bwr32(amiga *a, uint32_t addr, uint32_t v) { bus_write16(a, addr, (uint16_t)(v >> 16)); bus_write16(a, addr + 2, (uint16_t)v); }

uint8_t amiga_peek(amiga *a, uint32_t addr) {
    uint8_t *m = ram_at(a, addr);
    return m ? *m : 0;
}

// ---------------------------------------------------------------------------
// Interrupts

static void update_irq(amiga *a) {
    int lvl = 0;
    if (a->intena & 0x4000) {
        uint16_t p = a->intreq & a->intena & 0x3FFF;
        if (p & 0x2000) lvl = 6;
        else if (p & 0x1800) lvl = 5;
        else if (p & 0x0780) lvl = 4;
        else if (p & 0x0070) lvl = 3;
        else if (p & 0x0008) lvl = 2;
        else if (p & 0x0007) lvl = 1;
    }
    a->cpu.irq_level = lvl;
}

static void int_raise(amiga *a, uint16_t bit) {
    a->intreq |= bit;
    update_irq(a);
}

// ---------------------------------------------------------------------------
// CIAs (8520). E clock = CPU clock / 10.

static void cia_irq(amiga *a, int which, uint8_t bit) {
    amiga_cia *c = &a->cia[which];
    c->icr |= bit;
    if (c->icr_mask & bit) int_raise(a, which ? 0x2000 : 0x0008);
}

static void cia_timers(amiga *a, int which) {
    amiga_cia *c = &a->cia[which];
    unsigned long now = a->cpu.cyc;
    if (now < c->e_last + 10) return;
    unsigned long ticks = (now - c->e_last) / 10;
    c->e_last += ticks * 10;
    unsigned long ua = 0;
    if ((c->cra & 1) && !(c->cra & 0x20)) {
        unsigned long left = ticks;
        while (left && (c->cra & 1)) {
            unsigned long t = (unsigned long)c->ta + 1;
            if (left < t) { c->ta = (uint16_t)(c->ta - left); break; }
            left -= t;
            ua++;
            c->ta = c->ta_latch;
            cia_irq(a, which, 0x01);
            if (c->cra & 0x08) { c->cra &= (uint8_t)~1; break; }
        }
    }
    if (c->crb & 1) {
        int mode = (c->crb >> 5) & 3;
        unsigned long left = mode == 0 ? ticks : mode == 2 ? ua : 0;
        while (left && (c->crb & 1)) {
            unsigned long t = (unsigned long)c->tb + 1;
            if (left < t) { c->tb = (uint16_t)(c->tb - left); break; }
            left -= t;
            c->tb = c->tb_latch;
            cia_irq(a, which, 0x02);
            if (c->crb & 0x08) { c->crb &= (uint8_t)~1; break; }
        }
    }
}

static void cia_tod_tick(amiga *a, int which) {
    amiga_cia *c = &a->cia[which];
    if (c->tod_stopped) return;
    c->tod = (c->tod + 1) & 0xFFFFFF;
    if (c->tod == c->tod_alarm) cia_irq(a, which, 0x04);
}

static void kbd_send(amiga *a) {
    if (a->kbd_wait_ack) {
        if (a->cpu.cyc - a->kbd_next < 3500000UL) return;  // no handshake: give up on it
        a->kbd_wait_ack = 0;
    }
    if (a->kbd_head == a->kbd_tail || a->cpu.cyc < a->kbd_next) return;
    uint8_t code = a->kbd_queue[a->kbd_head];
    a->kbd_head = (a->kbd_head + 1) % 32;
    a->cia[0].sdr = (uint8_t)~((code << 1) | (code >> 7));
    a->kbd_wait_ack = 1;
    a->kbd_next = a->cpu.cyc;
    cia_irq(a, 0, 0x08);
}

static void disk_lines(amiga *a, uint8_t prb);

static uint8_t cia_read(amiga *a, int which, int reg) {
    amiga_cia *c = &a->cia[which];
    cia_timers(a, which);
    switch (reg) {
    case 0:
        if (which == 0) {
            uint8_t v = 0xFF;
            if (a->inputs & AMIGA_FIRE) v &= (uint8_t)~0x80;
            if (a->inputs & AMIGA_FIRE2) v &= (uint8_t)~0x40;
            if (a->selected) {
                if (a->motor && a->disk_in) v &= (uint8_t)~0x20;   // /RDY
                if (a->cyl == 0) v &= (uint8_t)~0x10;              // /TK0
                v &= (uint8_t)~0x08;                               // /WPRO: protected
                if (!a->disk_in) v &= (uint8_t)~0x04;              // /CHNG
            }
            return (uint8_t)((v & ~c->ddra) | (c->pra & c->ddra));
        }
        return (uint8_t)((0xFF & ~c->ddra) | (c->pra & c->ddra));
    case 1: return (uint8_t)((0xFF & ~c->ddrb) | (c->prb & c->ddrb));
    case 2: return c->ddra;
    case 3: return c->ddrb;
    case 4: return (uint8_t)c->ta;
    case 5: return (uint8_t)(c->ta >> 8);
    case 6: return (uint8_t)c->tb;
    case 7: return (uint8_t)(c->tb >> 8);
    case 8: { uint32_t t = c->tod_latched ? c->tod_latch : c->tod; c->tod_latched = 0; return (uint8_t)t; }
    case 9: return (uint8_t)((c->tod_latched ? c->tod_latch : c->tod) >> 8);
    case 10: c->tod_latch = c->tod; c->tod_latched = 1; return (uint8_t)(c->tod >> 16);
    case 12: return c->sdr;
    case 13: {
        uint8_t v = c->icr;
        if (c->icr & c->icr_mask) v |= 0x80;
        c->icr = 0;
        return v;
    }
    case 14: return (uint8_t)(c->cra & ~0x10);
    case 15: return (uint8_t)(c->crb & ~0x10);
    }
    return 0xFF;
}

static void cia_write(amiga *a, int which, int reg, uint8_t v) {
    amiga_cia *c = &a->cia[which];
    cia_timers(a, which);
    switch (reg) {
    case 0: c->pra = v; break;
    case 1:
        c->prb = v;
        if (which == 1) disk_lines(a, (uint8_t)((v & c->ddrb) | ~c->ddrb));
        break;
    case 2: c->ddra = v; break;
    case 3: c->ddrb = v; if (which == 1) disk_lines(a, (uint8_t)((c->prb & v) | ~v)); break;
    case 4: c->ta_latch = (uint16_t)((c->ta_latch & 0xFF00) | v); break;
    case 5:
        c->ta_latch = (uint16_t)((c->ta_latch & 0x00FF) | v << 8);
        if (!(c->cra & 1)) c->ta = c->ta_latch;
        if (c->cra & 0x08) { c->ta = c->ta_latch; c->cra |= 1; }
        break;
    case 6: c->tb_latch = (uint16_t)((c->tb_latch & 0xFF00) | v); break;
    case 7:
        c->tb_latch = (uint16_t)((c->tb_latch & 0x00FF) | v << 8);
        if (!(c->crb & 1)) c->tb = c->tb_latch;
        if (c->crb & 0x08) { c->tb = c->tb_latch; c->crb |= 1; }
        break;
    case 8:
        if (c->crb & 0x80) c->tod_alarm = (c->tod_alarm & 0xFFFF00) | v;
        else { c->tod = (c->tod & 0xFFFF00) | v; c->tod_stopped = 0; }
        break;
    case 9:
        if (c->crb & 0x80) c->tod_alarm = (c->tod_alarm & 0xFF00FF) | (uint32_t)v << 8;
        else c->tod = (c->tod & 0xFF00FF) | (uint32_t)v << 8;
        break;
    case 10:
        if (c->crb & 0x80) c->tod_alarm = (c->tod_alarm & 0x00FFFF) | (uint32_t)v << 16;
        else { c->tod = (c->tod & 0x00FFFF) | (uint32_t)v << 16; c->tod_stopped = 1; }
        break;
    case 12: c->sdr = v; if (c->cra & 0x40) cia_irq(a, which, 0x08); break;
    case 13:
        if (v & 0x80) c->icr_mask |= (uint8_t)(v & 0x7F);
        else c->icr_mask &= (uint8_t)~v;
        if (c->icr & c->icr_mask) int_raise(a, which ? 0x2000 : 0x0008);
        break;
    case 14:
        if (which == 0 && (c->cra & 0x40) && !(v & 0x40) && a->kbd_wait_ack) {  // keyboard handshake done
            a->kbd_wait_ack = 0;
            a->kbd_next = a->cpu.cyc + 1500;
        }
        if (v & 0x10) c->ta = c->ta_latch;
        c->cra = (uint8_t)(v & ~0x10);
        break;
    case 15:
        if (v & 0x10) c->tb = c->tb_latch;
        c->crb = (uint8_t)(v & ~0x10);
        break;
    }
}

// ---------------------------------------------------------------------------
// Floppy drive: MFM tracks made from the ADF's sectors.

static uint32_t mfm_long(uint32_t d, int *prev) {
    d &= 0x55555555u;
    uint32_t c = ~((d << 1) | (d >> 1)) & 0xAAAAAAAAu;
    if (*prev) c &= 0x7FFFFFFFu;
    *prev = (int)(d & 1);
    return d | c;
}

static void make_track(amiga *a, int track) {
    uint16_t *w = a->mfm;
    int n = 0, prev = 0;
    const uint8_t *src = a->adf + (size_t)track * 11 * 512;
#define PUT32(x) do { uint32_t v_ = (x); w[n++] = (uint16_t)(v_ >> 16); w[n++] = (uint16_t)v_; } while (0)
    for (int s = 0; s < 11; s++) {
        w[n++] = 0xAAAA; w[n++] = 0xAAAA;
        w[n++] = 0x4489; w[n++] = 0x4489;
        prev = 1;
        uint32_t info = 0xFF000000u | (uint32_t)track << 16 | (uint32_t)s << 8 | (uint32_t)(11 - s);
        uint32_t hdr[10];
        hdr[0] = (info >> 1) & 0x55555555u;
        hdr[1] = info & 0x55555555u;
        for (int i = 2; i < 10; i++) hdr[i] = 0;
        uint32_t hsum = 0;
        for (int i = 0; i < 10; i++) hsum ^= hdr[i];
        uint32_t data[256], dsum = 0;
        for (int i = 0; i < 128; i++) {
            uint32_t v = (uint32_t)src[s * 512 + i * 4] << 24 | (uint32_t)src[s * 512 + i * 4 + 1] << 16 |
                         (uint32_t)src[s * 512 + i * 4 + 2] << 8 | src[s * 512 + i * 4 + 3];
            data[i] = (v >> 1) & 0x55555555u;
            data[128 + i] = v & 0x55555555u;
        }
        for (int i = 0; i < 256; i++) dsum ^= data[i];
        for (int i = 0; i < 10; i++) PUT32(mfm_long(hdr[i], &prev));
        PUT32(mfm_long((hsum >> 1) & 0x55555555u, &prev));
        PUT32(mfm_long(hsum & 0x55555555u, &prev));
        PUT32(mfm_long((dsum >> 1) & 0x55555555u, &prev));
        PUT32(mfm_long(dsum & 0x55555555u, &prev));
        for (int i = 0; i < 256; i++) PUT32(mfm_long(data[i], &prev));
    }
#undef PUT32
    while (n < AMIGA_TRACK_WORDS) w[n++] = prev ? 0x2AAA : 0xAAAA, prev = 0;
    a->mfm_track = track;
}

static void disk_lines(amiga *a, uint8_t prb) {
    uint8_t old = a->prb_last;
    a->prb_last = prb;
    int sel = !(prb & 0x08);
    if (sel && (old & 0x08)) {  // drive 0 selected: latch the motor line
        int m = !(prb & 0x80);
        if (m && !a->motor) a->motor_since = a->cpu.cyc;
        a->motor = m;
    }
    a->selected = sel;
    a->side = (prb & 0x04) ? 0 : 1;
    if (sel && (old & 0x01) && !(prb & 0x01)) {  // /STEP pulse
        if (prb & 0x02) { if (a->cyl > 0) a->cyl--; }
        else if (a->cyl < 79) a->cyl++;
    }
}

static int disk_pos(amiga *a) {
    return (int)(((a->cpu.cyc - a->motor_since) / WORD_CYCLES) % AMIGA_TRACK_WORDS);
}

static void disk_dma_start(amiga *a) {
    int words = a->dsklen & 0x3FFF;
    if (a->dsklen & 0x4000) {  // writing: not kept
        a->dsk_end = a->cpu.cyc + (unsigned long)words * WORD_CYCLES;
        return;
    }
    int track = a->cyl * 2 + a->side;
    if (!a->disk_in || !a->motor) {
        a->dsk_end = a->cpu.cyc + (unsigned long)words * WORD_CYCLES;
        return;
    }
    if (a->mfm_track != track) make_track(a, track);
    int pos = disk_pos(a);
    unsigned long wait = 0;
    if (a->adkcon & 0x0400) {  // WORDSYNC: start after the next sync word
        int k;
        for (k = 0; k < AMIGA_TRACK_WORDS; k++) if (a->mfm[(pos + k) % AMIGA_TRACK_WORDS] == a->dsksync) break;
        pos = (pos + k + 1) % AMIGA_TRACK_WORDS;
        wait = (unsigned long)(k + 1) * WORD_CYCLES;
        int_raise(a, 0x1000);  // DSKSYNC
    }
    for (int i = 0; i < words; i++) {
        chip_w16(a, a->dskpt, a->mfm[(pos + i) % AMIGA_TRACK_WORDS]);
        a->dskpt = (a->dskpt + 2) & CHIP_MASK;
    }
    a->dsk_end = a->cpu.cyc + wait + (unsigned long)words * WORD_CYCLES;
    if (!a->dsk_end) a->dsk_end = 1;
}

// ---------------------------------------------------------------------------
// Blitter

static uint16_t minterm(uint8_t mt, uint16_t a, uint16_t b, uint16_t c) {
    uint16_t d = 0;
    if (mt & 0x80) d |= a & b & c;
    if (mt & 0x40) d |= a & b & ~c;
    if (mt & 0x20) d |= a & ~b & c;
    if (mt & 0x10) d |= a & ~b & ~c;
    if (mt & 0x08) d |= ~a & b & c;
    if (mt & 0x04) d |= ~a & b & ~c;
    if (mt & 0x02) d |= ~a & ~b & c;
    if (mt & 0x01) d |= ~a & ~b & ~c;
    return d;
}

static void blit_line(amiga *a, int len) {
    uint16_t con0 = a->bltcon0, con1 = a->bltcon1;
    uint32_t cpt = a->bltpt[2], dpt = a->bltpt[3];
    int16_t acc = (int16_t)a->bltpt[0];
    int sign = (con1 & 0x40) != 0, sing = (con1 & 0x02) != 0, onedot = 0;
    int ash = con0 >> 12, bsh = con1 >> 12;
    uint16_t bdat = (uint16_t)((a->bltdat[1] >> bsh) | (a->bltdat[1] << (16 - bsh)));
    uint16_t pattern = a->bltdat[0];
    int zero = 1;
    for (int i = 0; i < len; i++) {
        uint16_t ahold = (uint16_t)(pattern >> ash);
        uint16_t bhold = (bdat & 1) ? 0xFFFF : 0;
        uint16_t c = chip_r16(a, cpt);
        uint16_t d = minterm((uint8_t)con0, ahold, bhold, c);
        if (d) zero = 0;
        int put = !sing || !onedot;
        onedot = 1;
        // step
        if (con0 & 0x0800) acc = (int16_t)(acc + (sign ? a->bltmod[1] : a->bltmod[0]));
#define INCX() do { if (++ash == 16) { ash = 0; cpt += 2; } } while (0)
#define DECX() do { if (ash-- == 0) { ash = 15; cpt -= 2; } } while (0)
#define INCY() do { cpt += (uint32_t)(int32_t)a->bltmod[2]; onedot = 0; } while (0)
#define DECY() do { cpt -= (uint32_t)(int32_t)a->bltmod[2]; onedot = 0; } while (0)
        if (!sign) {
            if (con1 & 0x10) { if (con1 & 0x08) DECY(); else INCY(); }
            else { if (con1 & 0x08) DECX(); else INCX(); }
        }
        if (con1 & 0x10) { if (con1 & 0x04) DECX(); else INCX(); }
        else { if (con1 & 0x04) DECY(); else INCY(); }
#undef INCX
#undef DECX
#undef INCY
#undef DECY
        sign = acc < 0;
        bdat = (uint16_t)((bdat << 1) | (bdat >> 15));
        if (put) chip_w16(a, dpt, d);
        dpt = cpt;
    }
    a->bltpt[0] = (a->bltpt[0] & 0xFFFF0000u) | (uint16_t)acc;
    a->bltpt[2] = cpt & CHIP_MASK;
    a->bltpt[3] = dpt & CHIP_MASK;
    a->bltcon0 = (uint16_t)((con0 & 0x0FFF) | ash << 12);
    a->bltcon1 = (uint16_t)((con1 & ~0x40) | (sign ? 0x40 : 0));
    a->blt_zero = (uint8_t)zero;
}

static void blit(amiga *a, uint16_t size) {
    int h = size >> 6, w = size & 63;
    if (!h) h = 1024;
    if (!w) w = 64;
    uint16_t con0 = a->bltcon0, con1 = a->bltcon1;
    if (con1 & 1) {
        blit_line(a, h);
        a->blt_end = a->cpu.cyc + (unsigned long)h * 8;
        return;
    }
    int desc = (con1 & 2) != 0, use = con0 >> 8 & 15;
    int ash = con0 >> 12, bsh = con1 >> 12;
    uint8_t mt = (uint8_t)con0;
    int fill = con1 & 0x18, efe = (con1 & 0x10) != 0;
    int step = desc ? -2 : 2;
    uint16_t aold = 0, bold = 0;
    int zero = 1;
    for (int y = 0; y < h; y++) {
        int fc = (con1 & 4) != 0;
        for (int x = 0; x < w; x++) {
            uint16_t av = (use & 8) ? chip_r16(a, a->bltpt[0]) : a->bltdat[0];
            if (use & 8) { a->bltdat[0] = av; a->bltpt[0] += (uint32_t)step; }
            uint16_t bv = (use & 4) ? chip_r16(a, a->bltpt[1]) : a->bltdat[1];
            if (use & 4) { a->bltdat[1] = bv; a->bltpt[1] += (uint32_t)step; }
            uint16_t cv = (use & 2) ? chip_r16(a, a->bltpt[2]) : a->bltdat[2];
            if (use & 2) a->bltpt[2] += (uint32_t)step;
            uint16_t am = av;
            if (x == 0) am &= a->bltafwm;
            if (x == w - 1) am &= a->bltalwm;
            uint16_t as, bs;
            if (!desc) {
                as = (uint16_t)((((uint32_t)aold << 16) | am) >> ash);
                bs = (uint16_t)((((uint32_t)bold << 16) | bv) >> bsh);
            } else {
                as = (uint16_t)((((uint32_t)am << 16) | aold) >> (16 - ash));
                bs = (uint16_t)((((uint32_t)bv << 16) | bold) >> (16 - bsh));
            }
            aold = am;
            bold = bv;
            uint16_t d = minterm(mt, as, bs, cv);
            if (fill) {
                uint16_t out = 0;
                for (int i = 0; i < 16; i++) {
                    int bit = (d >> i) & 1;
                    if (efe) { if (bit) fc ^= 1; if (fc) out |= (uint16_t)(1 << i); }
                    else { if (bit || fc) out |= (uint16_t)(1 << i); if (bit) fc ^= 1; }
                }
                d = out;
            }
            if (d) zero = 0;
            if (use & 1) { chip_w16(a, a->bltpt[3], d); a->bltpt[3] += (uint32_t)step; }
        }
        for (int c = 0; c < 4; c++) {
            if (!(use & (8 >> c))) continue;
            a->bltpt[c] += (uint32_t)(int32_t)(desc ? -a->bltmod[c] : a->bltmod[c]);
        }
    }
    for (int c = 0; c < 4; c++) a->bltpt[c] &= CHIP_MASK;
    a->blt_zero = (uint8_t)zero;
    int chans = 0;
    for (int c = 0; c < 4; c++) chans += (use >> c) & 1;
    a->blt_end = a->cpu.cyc + (unsigned long)(w * h) * 2 * (unsigned long)(chans < 2 ? 2 : chans);
}

// ---------------------------------------------------------------------------
// Audio (Paula)

static void voice_start(amiga *a, int n) {
    amiga_voice *v = &a->voice[n];
    v->pt = v->lc;
    v->count = v->len;
    v->dat = chip_r16(a, v->pt);
    v->pt = (v->pt + 2) & CHIP_MASK;
    v->which = 0;
    v->clock = v->per < 124 ? 124 : v->per;
    v->on = 1;
    int_raise(a, (uint16_t)(0x0080 << n));
}

static void voice_step(amiga *a, int n) {
    amiga_voice *v = &a->voice[n];
    if (!v->which) { v->out = (int8_t)(v->dat >> 8); v->which = 1; return; }
    v->out = (int8_t)v->dat;
    v->which = 0;
    if (!(a->dmacon & 0x200) || !(a->dmacon & (1 << n))) { v->on = 0; return; }
    if (v->count <= 1) {
        v->pt = v->lc;
        v->count = v->len;
        int_raise(a, (uint16_t)(0x0080 << n));
    } else v->count--;
    v->dat = chip_r16(a, v->pt);
    v->pt = (v->pt + 2) & CHIP_MASK;
}

static void audio_catch_up(amiga *a) {
    const double step = CPU_HZ / AMIGA_AUDIO_RATE;
    const double cc = CPU_HZ / 2 / AMIGA_AUDIO_RATE;  // colour clocks a sample
    while (a->sample_clock + step <= (double)a->cpu.cyc) {
        a->sample_clock += step;
        int32_t sum = 0;
        for (int n = 0; n < 4; n++) {
            amiga_voice *v = &a->voice[n];
            if (!v->on) continue;
            v->clock -= cc;
            while (v->clock <= 0 && v->on) {
                voice_step(a, n);
                v->clock += v->per < 124 ? 124 : v->per;
            }
            sum += v->out * (v->vol > 64 ? 64 : v->vol);
        }
        float in = (float)sum * 0.9f;
        a->lp += 0.45f * (in - a->lp);  // the A500's output filter, roughly
        float out = a->lp - a->dc_in + 0.995f * a->dc_out;
        a->dc_in = a->lp;
        a->dc_out = out;
        if (out > 32767.0f) out = 32767.0f;
        if (out < -32768.0f) out = -32768.0f;
        if (a->sample_count < AMIGA_MAX_SAMPLES) a->samples[a->sample_count++] = (int16_t)out;
    }
}

// ---------------------------------------------------------------------------
// Custom registers

static unsigned long hpos_now(amiga *a) {
    unsigned long t = a->cpu.cyc > a->line_start ? a->cpu.cyc - a->line_start : 0;
    return t / 2;
}

static void record(amiga *a, uint16_t reg, uint16_t v) {
    if (a->nev < 256) {
        a->ev[a->nev].hpos = (uint16_t)hpos_now(a);
        a->ev[a->nev].reg = reg;
        a->ev[a->nev].val = v;
        a->nev++;
    }
}

static uint16_t setclr(uint16_t old, uint16_t v) { return (v & 0x8000) ? (uint16_t)(old | (v & 0x7FFF)) : (uint16_t)(old & ~v); }

static void custom_write(amiga *a, uint32_t reg, uint16_t v) {
    reg &= 0x1FE;
    if (reg >= 0x180 && reg < 0x1C0) { a->color[(reg - 0x180) >> 1] = v & 0xFFF; record(a, (uint16_t)reg, v & 0xFFF); return; }
    if (reg >= 0x0A0 && reg < 0x0E0) {
        audio_catch_up(a);
        amiga_voice *vc = &a->voice[(reg - 0xA0) >> 4];
        switch (reg & 15) {
        case 0: vc->lc = (vc->lc & 0xFFFF) | (uint32_t)(v & 7) << 16; break;
        case 2: vc->lc = (vc->lc & 0x70000) | (v & 0xFFFE); break;
        case 4: vc->len = v; break;
        case 6: vc->per = v; break;
        case 8: vc->vol = v & 0x7F; break;
        case 10:
            vc->dat = v;
            if (!(a->dmacon & (1 << ((reg - 0xA0) >> 4)))) { vc->which = 0; vc->on = 1; if (!vc->clock) vc->clock = vc->per; }
            break;
        }
        return;
    }
    if (reg >= 0x0E0 && reg < 0x0F8) {
        int p = (reg - 0xE0) >> 2;
        if (reg & 2) a->bplpt[p] = (a->bplpt[p] & 0x70000) | (v & 0xFFFE);
        else a->bplpt[p] = (a->bplpt[p] & 0xFFFF) | (uint32_t)(v & 7) << 16;
        return;
    }
    if (reg >= 0x120 && reg < 0x140) {
        int s = (reg - 0x120) >> 2;
        if (reg & 2) a->spr[s].pt = (a->spr[s].pt & 0x70000) | (v & 0xFFFE);
        else a->spr[s].pt = (a->spr[s].pt & 0xFFFF) | (uint32_t)(v & 7) << 16;
        return;
    }
    if (reg >= 0x140 && reg < 0x180) {
        amiga_sprite *sp = &a->spr[(reg - 0x140) >> 3];
        switch (reg & 6) {
        case 0: sp->pos = v; break;
        case 2: sp->ctl = v; sp->armed = 0; break;
        case 4: sp->data = v; sp->armed = 1; break;
        case 6: sp->datb = v; break;
        }
        return;
    }
    switch (reg) {
    case 0x020: a->dskpt = (a->dskpt & 0xFFFF) | (uint32_t)(v & 7) << 16; break;
    case 0x022: a->dskpt = (a->dskpt & 0x70000) | (v & 0xFFFE); break;
    case 0x024:
        if ((v & 0x8000) && (a->dsklen_prev & 0x8000) && (a->dmacon & 0x210) == 0x210) {
            a->dsklen = v;
            disk_dma_start(a);
        }
        if (!(v & 0x8000)) a->dsk_end = 0;
        a->dsklen_prev = v;
        a->dsklen = v;
        break;
    case 0x02E: a->copcon = v; break;
    case 0x034: a->potgo = v; break;
    case 0x040: a->bltcon0 = v; break;
    case 0x042: a->bltcon1 = v; break;
    case 0x044: a->bltafwm = v; break;
    case 0x046: a->bltalwm = v; break;
    case 0x048: case 0x04C: case 0x050: case 0x054: {
        int c = reg == 0x050 ? 0 : reg == 0x04C ? 1 : reg == 0x048 ? 2 : 3;
        a->bltpt[c] = (a->bltpt[c] & 0xFFFF) | (uint32_t)(v & 7) << 16;
        break;
    }
    case 0x04A: case 0x04E: case 0x052: case 0x056: {
        int c = reg == 0x052 ? 0 : reg == 0x04E ? 1 : reg == 0x04A ? 2 : 3;
        a->bltpt[c] = (a->bltpt[c] & 0x70000) | (v & 0xFFFE);
        break;
    }
    case 0x058: blit(a, v); break;
    case 0x060: a->bltmod[2] = (int16_t)(v & 0xFFFE); break;
    case 0x062: a->bltmod[1] = (int16_t)(v & 0xFFFE); break;
    case 0x064: a->bltmod[0] = (int16_t)(v & 0xFFFE); break;
    case 0x066: a->bltmod[3] = (int16_t)(v & 0xFFFE); break;
    case 0x070: a->bltdat[2] = v; break;
    case 0x072: a->bltdat[1] = v; break;
    case 0x074: a->bltdat[0] = v; break;
    case 0x07E: a->dsksync = v; break;
    case 0x080: a->cop1lc = (a->cop1lc & 0xFFFF) | (uint32_t)(v & 7) << 16; break;
    case 0x082: a->cop1lc = (a->cop1lc & 0x70000) | (v & 0xFFFE); break;
    case 0x084: a->cop2lc = (a->cop2lc & 0xFFFF) | (uint32_t)(v & 7) << 16; break;
    case 0x086: a->cop2lc = (a->cop2lc & 0x70000) | (v & 0xFFFE); break;
    case 0x088: a->coppc = a->cop1lc; a->cop_state = 0; a->cop_time = a->cpu.cyc + 4; break;
    case 0x08A: a->coppc = a->cop2lc; a->cop_state = 0; a->cop_time = a->cpu.cyc + 4; break;
    case 0x08E: a->diwstrt = v; break;
    case 0x090: a->diwstop = v; break;
    case 0x092: a->ddfstrt = v & 0xFC; break;
    case 0x094: a->ddfstop = v & 0xFC; break;
    case 0x096: {
        uint16_t old = a->dmacon;
        audio_catch_up(a);
        a->dmacon = setclr(a->dmacon, v) & 0x07FF;
        for (int n = 0; n < 4; n++) {
            int was = (old & 0x200) && (old & (1 << n)), now = (a->dmacon & 0x200) && (a->dmacon & (1 << n));
            if (now && !was) voice_start(a, n);
            if (!now && was) a->voice[n].on = 0;
        }
        if ((a->dmacon & 0x280) == 0x280 && (old & 0x280) != 0x280 && a->cop_state == 2) { /* stays stopped until the next frame */ }
        break;
    }
    case 0x098: a->clxcon = v; break;
    case 0x09A: a->intena = setclr(a->intena, v); update_irq(a); break;
    case 0x09C: a->intreq = setclr(a->intreq, v) & 0x7FFF; update_irq(a); break;
    case 0x09E: a->adkcon = setclr(a->adkcon, v); break;
    case 0x100: a->bplcon0 = v; record(a, 0x100, v); break;
    case 0x102: a->bplcon1 = v; record(a, 0x102, v); break;
    case 0x104: a->bplcon2 = v; record(a, 0x104, v); break;
    case 0x108: a->bpl1mod = (int16_t)(v & 0xFFFE); break;
    case 0x10A: a->bpl2mod = (int16_t)(v & 0xFFFE); break;
    default: break;
    }
}

static uint16_t custom_read(amiga *a, uint32_t reg) {
    switch (reg & 0x1FE) {
    case 0x002: {
        uint16_t v = a->dmacon & 0x07FF;
        if (a->blt_end > a->cpu.cyc) v |= 0x4000;
        if (a->blt_zero) v |= 0x2000;
        return v;
    }
    case 0x004: {
        int line = (int)((a->cpu.cyc - a->frame_start) / LINE_CYCLES);
        if (line >= LINES) line = LINES - 1;
        return (uint16_t)(0x8000 | ((line >> 8) & 1));
    }
    case 0x006: {
        unsigned long t = a->cpu.cyc - a->frame_start;
        int line = (int)(t / LINE_CYCLES);
        if (line >= LINES) line = LINES - 1;
        return (uint16_t)((line & 0xFF) << 8 | ((t % LINE_CYCLES) / 2));
    }
    case 0x00A: return a->joy0dat;
    case 0x00C: {
        uint16_t v = 0;
        uint32_t in = a->inputs;
        if (in & AMIGA_RIGHT) v |= 0x0002;
        if (in & AMIGA_LEFT) v |= 0x0200;
        if (in & AMIGA_DOWN) v ^= 0x0001;
        if (in & AMIGA_UP) v ^= 0x0100;
        return v;
    }
    case 0x00E: { uint16_t v = a->clxdat | 0x8000; a->clxdat = 0; return v; }
    case 0x010: return a->adkcon;
    case 0x016: return 0xFF00;
    case 0x018: return 0x3000;
    case 0x01A: {
        uint16_t v = 0;
        if (a->dsk_end > a->cpu.cyc) v |= 0x4000;
        if (a->motor && a->disk_in) {
            int pos = disk_pos(a);
            if (a->mfm_track != a->cyl * 2 + a->side) make_track(a, a->cyl * 2 + a->side);
            uint16_t w = a->mfm[pos];
            if (w == a->dsksync) v |= 0x1000;
            v |= 0x8000 | (uint16_t)(((a->cpu.cyc / (WORD_CYCLES / 2)) & 1) ? (w & 0xFF) : (w >> 8));
        }
        return v;
    }
    case 0x01C: return a->intena;
    case 0x01E: return a->intreq;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Copper

static int cop_compare(uint16_t ir1, uint16_t ir2, int line, int hpos) {
    int vp = ir1 >> 8, hp = ir1 & 0xFE, vm = ((ir2 >> 8) & 0x7F) | 0x80, hm = ir2 & 0xFE;
    int v = line & 0xFF;
    if ((v & vm) > (vp & vm)) return 1;
    if ((v & vm) < (vp & vm)) return 0;
    return (hpos & hm) >= (hp & hm);
}

// When a WAIT is met: the CPU cycle, or 0 if not this frame.
static unsigned long cop_wake(amiga *a, uint16_t ir1, uint16_t ir2, unsigned long from) {
    unsigned long t = from - a->frame_start;
    int line = (int)(t / LINE_CYCLES), h = (int)((t % LINE_CYCLES) / 2);
    for (; line < LINES; line++, h = 0)
        for (int x = h; x < 227; x += 1)
            if (cop_compare(ir1, ir2, line, x)) return a->frame_start + (unsigned long)line * LINE_CYCLES + (unsigned long)x * 2;
    return 0;
}

static void copper_step(amiga *a) {
    if (!(a->dmacon & 0x200) || !(a->dmacon & 0x80)) { a->cop_time = a->cpu.cyc + LINE_CYCLES; return; }
    if (a->cop_state == 1) {  // woken from a WAIT
        a->cop_state = 0;
    }
    uint16_t ir1 = chip_r16(a, a->coppc), ir2 = chip_r16(a, a->coppc + 2);
    a->coppc = (a->coppc + 4) & CHIP_MASK;
    if (!(ir1 & 1)) {  // MOVE
        uint16_t reg = ir1 & 0x1FE;
        if (reg < 0x40 || (reg < 0x80 && !(a->copcon & 2))) { a->cop_state = 2; return; }
        custom_write(a, reg, ir2);
        a->cop_time += 8;
        return;
    }
    if (ir2 & 1) {  // SKIP
        unsigned long t = a->cop_time - a->frame_start;
        if (cop_compare(ir1, ir2, (int)(t / LINE_CYCLES), (int)((t % LINE_CYCLES) / 2))) a->coppc = (a->coppc + 4) & CHIP_MASK;
        a->cop_time += 8;
        return;
    }
    unsigned long wake = cop_wake(a, ir1, ir2, a->cop_time);
    if (!wake) { a->cop_state = 2; return; }
    if (!(ir2 & 0x8000) && a->blt_end > wake) wake = a->blt_end;  // also waits for the blitter
    a->cop_time = wake + 4;
    a->cop_state = 1;
}

// ---------------------------------------------------------------------------
// The picture

static uint32_t rgb12(uint16_t c) {
    return 0xFF000000u | (uint32_t)((c >> 8) & 15) * 0x110000u | (uint32_t)((c >> 4) & 15) * 0x1100u | (uint32_t)(c & 15) * 0x11u;
}

static int diw_v(amiga *a, int line) {
    int vstart = a->diwstrt >> 8, vstop = (a->diwstop >> 8) | ((a->diwstop & 0x8000) ? 0 : 0x100);
    return line >= vstart && line < vstop;
}

static void fetch_line(amiga *a) {
    a->fetch_done = 1;
    a->fetched_words = 0;
    int planes = (a->bplcon0 >> 12) & 7;
    if (planes > 6) planes = 6;
    if (!planes || (a->dmacon & 0x300) != 0x300 || !diw_v(a, a->line)) return;
    int hires = (a->bplcon0 & 0x8000) != 0;
    int words = hires ? ((a->ddfstop - a->ddfstrt) / 4 + 2) : ((a->ddfstop - a->ddfstrt) / 8 + 1);
    if (words < 0) words = 0;
    if (words > 64) words = 64;
    for (int p = 0; p < planes; p++) {
        for (int i = 0; i < words; i++) a->plane[p][i] = chip_r16(a, a->bplpt[p] + (uint32_t)i * 2);
        a->bplpt[p] = (a->bplpt[p] + (uint32_t)words * 2 + (uint32_t)(int32_t)((p & 1) ? a->bpl2mod : a->bpl1mod)) & CHIP_MASK;
    }
    for (int p = planes; p < 6; p++) memset(a->plane[p], 0, sizeof a->plane[p]);
    a->fetched_words = words;
    a->fetched_hires = hires;
    a->line_shown_start = 2 * a->ddfstrt + (hires ? 0x09 : 0x11);
}

static void sprites_line(amiga *a) {
    if (!(a->dmacon & 0x200) || !(a->dmacon & 0x20) || a->line < 25) return;
    for (int s = 0; s < 8; s++) {
        amiga_sprite *sp = &a->spr[s];
        if (sp->state == 3) continue;
        if (sp->state == 0 || (sp->state == 2 && a->line >= sp->vstop)) {
            sp->pos = chip_r16(a, sp->pt);
            sp->ctl = chip_r16(a, sp->pt + 2);
            sp->pt = (sp->pt + 4) & CHIP_MASK;
            sp->armed = 0;
            if (!sp->pos && !sp->ctl) { sp->state = 3; continue; }
            sp->vstart = (sp->pos >> 8) | ((sp->ctl & 4) << 6);
            sp->vstop = (sp->ctl >> 8) | ((sp->ctl & 2) << 7);
            sp->state = 1;
        }
        if (sp->state == 1 && a->line >= sp->vstart) sp->state = 2;
        if (sp->state == 2) {
            if (a->line >= sp->vstop) { sp->armed = 0; continue; }
            sp->data = chip_r16(a, sp->pt);
            sp->datb = chip_r16(a, sp->pt + 2);
            sp->pt = (sp->pt + 4) & CHIP_MASK;
            sp->armed = 1;
        }
    }
}

static void render_line(amiga *a) {
    int y = a->line - DISPLAY_TOP;
    if (y < 0 || y >= AMIGA_H) return;
    uint32_t *out = a->frame + y * AMIGA_W;
    uint16_t col[32];
    memcpy(col, a->line_color, sizeof col);
    uint16_t con0 = a->line_bplcon0, con1 = a->line_bplcon1, con2 = a->line_bplcon2;
    int vin = diw_v(a, a->line);
    int hstart = a->diwstrt & 0xFF, hstop = (a->diwstop & 0xFF) | 0x100;
    int ev = 0;
    uint16_t ham = col[0];
    for (int hx = 0; hx < AMIGA_W; hx++) {
        int x = DISPLAY_LEFT + (hx >> 1);  // lores position
        while (ev < a->nev && 2 * a->ev[ev].hpos + 1 <= x) {
            uint16_t r = a->ev[ev].reg, v = a->ev[ev].val;
            if (r >= 0x180) col[(r - 0x180) >> 1] = v;
            else if (r == 0x100) con0 = v;
            else if (r == 0x102) con1 = v;
            else if (r == 0x104) con2 = v;
            ev++;
        }
        if (!vin || x < hstart || x >= hstop) { out[hx] = rgb12(col[0]); continue; }
        int planes = (con0 >> 12) & 7;
        int idx = 0;
        if (a->fetched_words && planes) {
            int hires = a->fetched_hires;
            for (int p = 0; p < planes && p < 6; p++) {
                int delay = (p & 1) ? (con1 >> 4) & 15 : con1 & 15;
                int pos = hires ? (x - a->line_shown_start - delay) * 2 + (hx & 1) : x - a->line_shown_start - delay;
                if (pos < 0 || pos >= a->fetched_words * 16) continue;
                if ((a->plane[p][pos >> 4] >> (15 - (pos & 15))) & 1) idx |= 1 << p;
            }
        }
        // playfields
        int dpf = (con0 & 0x0400) != 0, pf1 = 0, pf2 = 0, pfcol = 0, pfshow = 0;
        uint16_t c;
        if (dpf) {
            pf1 = (idx & 1) | ((idx >> 1) & 2) | ((idx >> 2) & 4);
            pf2 = ((idx >> 1) & 1) | ((idx >> 2) & 2) | ((idx >> 3) & 4);
            int pf2pri = (con2 & 0x40) != 0;
            if (pf2pri) { if (pf2) pfcol = 8 + pf2; else if (pf1) pfcol = pf1; }
            else { if (pf1) pfcol = pf1; else if (pf2) pfcol = 8 + pf2; }
            pfshow = pfcol != 0;
            c = col[pfcol];
        } else if ((con0 & 0x0800) && planes == 6) {  // HAM
            int ctl = idx >> 4, d = idx & 15;
            if (ctl == 0) ham = col[d];
            else if (ctl == 1) ham = (uint16_t)((ham & 0xFF0) | d);
            else if (ctl == 2) ham = (uint16_t)((ham & 0x0FF) | d << 8);
            else ham = (uint16_t)((ham & 0xF0F) | d << 4);
            c = ham;
            pfshow = idx != 0;
        } else if (planes == 6) {  // extra half-brite
            c = col[idx & 31];
            if (idx & 32) c = (uint16_t)((c >> 1) & 0x777);
            pfshow = idx != 0;
        } else {
            c = col[idx & 31];
            pfshow = idx != 0;
        }
        // sprites
        for (int s = 0; s < 8; s += 2) {
            amiga_sprite *e = &a->spr[s], *o = &a->spr[s + 1];
            int sc = 0;
            for (int k = 0; k < 2; k++) {
                amiga_sprite *sp = k ? o : e;
                if (!sp->armed) continue;
                int hs = ((sp->pos & 0xFF) << 1) | (sp->ctl & 1);
                int off = x - hs;
                if (off < 0 || off >= 16) continue;
                int v = ((sp->data >> (15 - off)) & 1) | (((sp->datb >> (15 - off)) & 1) << 1);
                if (k && (o->ctl & 0x80)) { sc |= v << 2; continue; }  // attached
                if (v && !sc) sc = v | (k ? 0x100 : 0);
            }
            if (!sc) continue;
            int attached = (o->ctl & 0x80) && o->armed;
            int ci;
            if (attached) ci = 16 + (sc & 15);
            else ci = 16 + s * 2 + (sc & 3);
            if (!attached && !(sc & 3)) continue;
            int pair = s >> 1;
            int pri = pfshow ? ((dpf && pfcol >= 8) ? ((con2 >> 3) & 7) : (con2 & 7)) : 8;
            if (pair < pri) c = col[ci & 31];
            break;
        }
        out[hx] = rgb12(c);
    }
}

// ---------------------------------------------------------------------------
// HLE Kickstart: a boot environment for the boot block

static uint32_t trap_addr(int lib, int lvo) { return TRAP_BASE + (uint32_t)lib * 0x1000 + (uint32_t)(lvo / 6) * 4; }

static void make_library(amiga *a, uint32_t base, int lib, int nvec) {
    for (int i = 1; i <= nvec; i++) {
        uint32_t e = base - (uint32_t)i * 6;
        bus_write16(a, e, 0x4EF9);  // jmp abs.l
        bwr32(a, e + 2, trap_addr(lib, i * 6));
    }
}

static void put_string(amiga *a, uint32_t at, const char *s) {
    for (; *s; s++) bus_write8(a, at++, (uint8_t)*s);
    bus_write8(a, at, 0);
}

static void get_string(amiga *a, uint32_t at, char *out, int max) {
    int i = 0;
    while (i < max - 1) { uint8_t c = bus_read8(a, at + (uint32_t)i); if (!c) break; out[i++] = (char)c; }
    out[i] = 0;
}

static uint32_t hle_alloc(amiga *a, uint32_t size, uint32_t flags) {
    uint32_t p = (a->alloc_next + 7) & ~7u;
    if (p + size > 0x7C000) return 0;
    a->alloc_next = p + size;
    if (flags & 0x10000) for (uint32_t i = 0; i < size; i++) bus_write8(a, p + i, 0);
    return p;
}

static void set_sr_(amiga *a, uint16_t sr) { set_sr(&a->cpu, sr); }

static void hle_rts(amiga *a) {
    m68k *z = &a->cpu;
    z->pc = brd32(a, z->a[7]);
    z->a[7] += 4;
}

static void trackdisk(amiga *a, uint32_t io) {
    uint16_t cmd = bus_read16(a, io + 28);
    uint32_t len = brd32(a, io + 36), data = brd32(a, io + 40), off = brd32(a, io + 44);
    bus_write8(a, io + 31, 0);
    switch (cmd & 0x7FFF) {
    case 2:  // CMD_READ
        logf_(a, "trackdisk read %06X <- %X (+%X)\n", data, off, len);
        for (uint32_t i = 0; i < len && off + i < AMIGA_ADF; i++) bus_write8(a, data + i, a->adf[off + i]);
        bwr32(a, io + 32, len);
        a->cyl = (int)(off / (512 * 22));
        a->cpu.cyc += len / 4;
        break;
    case 9:  // TD_MOTOR
        bwr32(a, io + 32, (uint32_t)a->motor);
        a->motor = len != 0;
        if (a->motor) a->motor_since = a->cpu.cyc;
        break;
    case 10: a->cyl = (int)(off / (512 * 22)); break;  // TD_SEEK
    case 13: bwr32(a, io + 32, 1); break;               // TD_CHANGENUM
    case 14: bwr32(a, io + 32, 0); break;               // TD_CHANGESTATE: a disk is in
    case 15: bwr32(a, io + 32, 1); break;               // TD_PROTSTATUS
    default: bwr32(a, io + 32, 0); break;
    }
    a->cpu.d[0] = 0;
}

static void hle(amiga *a) {
    m68k *z = &a->cpu;
    uint32_t off = z->pc - TRAP_BASE;
    int lib = (int)(off >> 12), lvo = (int)((off & 0xFFF) / 4) * 6;
    a->hle_calls++;
    if (lib == LIB_EXEC) {
        switch (lvo) {
        case 30: {  // Supervisor(a5)
            uint32_t ret = brd32(a, z->a[7]);
            z->a[7] += 4;
            uint16_t sr = z->sr;
            set_sr_(a, (uint16_t)(sr | 0x2000));
            z->a[7] -= 4; bwr32(a, z->a[7], ret);
            z->a[7] -= 2; bus_write16(a, z->a[7], sr);
            z->pc = z->a[5];
            return;
        }
        case 120: case 126: case 132: case 138: break;  // Disable Enable Forbid Permit
        case 150: {  // SuperState
            uint32_t ret = brd32(a, z->a[7]);
            z->a[7] += 4;
            if (!(z->sr & 0x2000)) { uint32_t usp = z->a[7]; set_sr_(a, (uint16_t)(z->sr | 0x2000)); z->d[0] = z->a[7]; z->a[7] = usp; }
            else z->d[0] = 0;
            z->pc = ret;
            return;
        }
        case 156: {  // UserState(d0)
            uint32_t ret = brd32(a, z->a[7]);
            uint32_t sp = z->a[7] + 4;
            set_sr_(a, (uint16_t)(z->sr & ~0x2000));
            z->a[7] = sp;
            z->pc = ret;
            return;
        }
        case 198: z->d[0] = hle_alloc(a, z->d[0], z->d[1]); logf_(a, "AllocMem -> %06X\n", z->d[0]); break;
        case 204: z->d[0] = z->a[1]; break;  // AllocAbs
        case 210: break;                     // FreeMem
        case 216: z->d[0] = 0x40000; break;  // AvailMem
        case 96: z->d[0] = 0; break;         // FindResident
        case 294: z->d[0] = BOOT_TASK; break;  // FindTask
        case 408: case 552: {                // (Old)OpenLibrary
            char name[64];
            get_string(a, z->a[1], name, sizeof name);
            logf_(a, "OpenLibrary %s\n", name);
            z->d[0] = !strcmp(name, "graphics.library") ? GFX_BASE : !strcmp(name, "dos.library") ? DOS_BASE : 0;
            break;
        }
        case 414: break;                     // CloseLibrary
        case 444: bwr32(a, z->a[1] + 20, 0x1C00); bus_write8(a, z->a[1] + 31, 0); z->d[0] = 0; break;  // OpenDevice
        case 450: break;                     // CloseDevice
        case 456: case 462: trackdisk(a, z->a[1]); break;  // DoIO SendIO
        case 468: z->d[0] = z->a[1]; break;  // CheckIO
        case 474: z->d[0] = 0; break;        // WaitIO
        case 480: break;                     // AbortIO
        case 168: case 174: case 162: case 180: break;  // AddIntServer RemIntServer SetIntVector Cause
        case 636: case 642: case 648: break;            // cache control
        default: logf_(a, "exec LVO -%d\n", lvo); z->d[0] = 0; break;
        }
    } else if (lib == LIB_GFX) {
        switch (lvo) {
        case 222: break;                                // LoadView
        case 228: if (a->blt_end > z->cyc) z->cyc = a->blt_end; break;  // WaitBlit
        case 270: {                                     // WaitTOF: wait for the next frame
            if (a->hle_wait_frame != (int)a->frames + 1) { a->hle_wait_frame = (int)a->frames + 1; }
            if ((int)a->frames < a->hle_wait_frame) { z->stopped = 2; return; }  // come back next frame
            break;
        }
        case 456: case 462: break;                      // OwnBlitter DisownBlitter
        default: logf_(a, "graphics LVO -%d\n", lvo); z->d[0] = 0; break;
        }
    } else {
        logf_(a, "library %d LVO -%d\n", lib, lvo);
        z->d[0] = 0;
    }
    hle_rts(a);
}

static void boot(amiga *a) {
    m68k *z = &a->cpu;
    // vectors: autovectors to stubs that acknowledge the interrupt, the rest to RTE
    for (int v = 2; v < 256; v++) bwr32(a, (uint32_t)v * 4, STUB_BASE);
    for (int l = 1; l <= 7; l++) bwr32(a, (uint32_t)(24 + l) * 4, STUB_BASE + (uint32_t)l * 16);
    bwr32(a, 4, EXEC_BASE);
    make_library(a, EXEC_BASE, LIB_EXEC, 105);
    bus_write16(a, EXEC_BASE + 20, 34);       // lib_Version
    bus_write16(a, EXEC_BASE + 34, 34);       // SoftVer
    bwr32(a, EXEC_BASE + 38, ~EXEC_BASE);      // ChkBase
    bwr32(a, EXEC_BASE + 62, 0x80000);         // MaxLocMem
    bwr32(a, EXEC_BASE + 78, 0xC80000);        // MaxExtMem
    bwr32(a, EXEC_BASE + 276, BOOT_TASK);      // ThisTask
    bus_write16(a, EXEC_BASE + 296, 0);       // AttnFlags: 68000
    bus_write8(a, EXEC_BASE + 530, 50);       // VBlankFrequency
    bus_write8(a, EXEC_BASE + 531, 50);       // PowerSupplyFrequency
    make_library(a, GFX_BASE, LIB_GFX, 170);
    bus_write16(a, GFX_BASE + 20, 34);
    bwr32(a, GFX_BASE + 38, SYS_COPPER);       // copinit
    bwr32(a, GFX_BASE + 50, SYS_COPPER);       // LOFlist
    bwr32(a, GFX_BASE + 54, SYS_COPPER);       // SHFlist
    make_library(a, DOS_BASE, LIB_DOS, 40);
    // a blank system display
    static const uint16_t cop[] = {0x0100, 0x0200, 0x0180, 0x0000, 0xFFFF, 0xFFFE};
    for (unsigned i = 0; i < sizeof cop / 2; i++) bus_write16(a, SYS_COPPER + i * 2, cop[i]);
    a->cop1lc = SYS_COPPER;
    a->dmacon = 0x03F0 & ~0x0100;  // DMAEN COPEN BLTEN SPREN DSKEN (no bitplanes)
    a->dmacon |= 0x0200;
    a->bplcon0 = 0x0200;
    a->diwstrt = 0x2C81; a->diwstop = 0x2CC1; a->ddfstrt = 0x38; a->ddfstop = 0xD0;
    a->intena = 0;
    // CIAs: as Kickstart leaves them
    a->cia[0].ddra = 0x03; a->cia[0].pra = 0x00;  // OVL off, LED on
    a->cia[1].ddrb = 0xFF; a->cia[1].prb = 0xFF;
    a->prb_last = 0xFF;
    a->cia[1].ddra = 0xC0; a->cia[1].pra = 0xFF;
    // the boot block, read as Kickstart would, with trackdisk's IORequest
    for (int i = 0; i < 1024; i++) bus_write8(a, BOOT_BLOCK + (uint32_t)i, a->adf[i]);
    bus_write16(a, BOOT_IOREQ + 28, 2);
    bwr32(a, BOOT_IOREQ + 20, 0x1C00);
    a->alloc_next = 0x8000;
    z->ssp = 0x80000 - 4;
    z->usp = 0x7E000;
    z->sr = 0x0000;
    z->a[7] = z->usp;
    z->a[1] = BOOT_IOREQ;
    z->a[6] = EXEC_BASE;
    // the boot block returns to Kickstart: a stop
    z->a[7] -= 4;
    bwr32(a, z->a[7], STUB_BASE + 0x80);
    z->pc = BOOT_BLOCK + 12;
    a->motor = 1;
    a->motor_since = 0;
    a->selected = 0;
}

// ---------------------------------------------------------------------------
// CPU slices, recompiled code

static void missed_add(amiga *a, uint32_t key) {
    a->ran_pages[key >> 11] |= (uint8_t)(1 << ((key >> 8) & 7));
    if (a->missed_count * 2 >= a->missed_cap) return;
    uint32_t h = (key * 2654435761u) & (uint32_t)(a->missed_cap - 1);
    while (a->missed[h] && a->missed[h] != key + 1) h = (h + 1) & (uint32_t)(a->missed_cap - 1);
    if (!a->missed[h]) { a->missed[h] = key + 1; a->missed_count++; }
}

static inline int in_ram(uint32_t pc) { return pc < 0x80000 || (pc >= 0xC00000 && pc < 0xC80000); }

static void step(amiga *a) {
    m68k *z = &a->cpu;
    if (z->pc >= TRAP_BASE && z->pc < TRAP_END) { hle(a); z->cyc += 20; return; }
    if (a->trace > 0) {
        a->trace--;
        fprintf(stderr, "%06X D0=%08X D1=%08X A0=%08X A1=%08X A7=%08X SR=%04X\n", z->pc, z->d[0], z->d[1], z->a[0], z->a[1], z->a[7], z->sr);
    }
    m68k_exec(z);
}

static void take_interrupts(m68k *z) {
    if (z->stopped == 2) return;
    int lvl = z->irq_level;
    if (lvl > 0 && (lvl == 7 || lvl > ((z->sr >> 8) & 7))) {
        m68k_take_interrupts(z);
        z->stopped = 0;
    }
}

static void hook_fallback(m68k *z) {
    amiga *a = (amiga *)z->userdata;
    if (z->stopped) { z->cyc += 4; return; }
    a->interp_steps++;
    if (in_ram(z->pc)) missed_add(a, z->pc);
    step(a);
}
static int hook_bank(m68k *z) { (void)z; return 0; }

typedef void (*m68k_run_fn)(m68k *z, unsigned long until);

static void run_cpu(amiga *a, unsigned long until) {
    m68k *z = &a->cpu;
    if (a->native_ok && !z->stopped) { ((m68k_run_fn)a->native.run)(z, until); return; }
    while (z->cyc < until) {
        take_interrupts(z);
        if (z->stopped) { if (z->stopped == 2) { z->cyc = until; return; } z->cyc += 4; continue; }
        if (in_ram(z->pc)) missed_add(a, z->pc);
        a->interp_steps++;
        step(a);
    }
}

// ---------------------------------------------------------------------------
// Frames

static void begin_line(amiga *a) {
    a->line_start = a->frame_start + (unsigned long)a->line * LINE_CYCLES;
    a->nev = 0;
    a->fetch_done = 0;
    memcpy(a->line_color, a->color, sizeof a->color);
    a->line_bplcon0 = a->bplcon0;
    a->line_bplcon1 = a->bplcon1;
    a->line_bplcon2 = a->bplcon2;
    if (a->line == 0) {
        int_raise(a, 0x0020);  // VERTB
        a->coppc = a->cop1lc;
        a->cop_state = 0;
        a->cop_time = a->line_start + 8;
        for (int s = 0; s < 8; s++) { a->spr[s].state = 0; a->spr[s].armed = 0; }
        cia_tod_tick(a, 0);
        if (a->cpu.stopped == 2) a->cpu.stopped = 0;
    }
    sprites_line(a);
}

static void end_line(amiga *a) {
    if (!a->fetch_done) fetch_line(a);
    render_line(a);
    cia_timers(a, 0);
    cia_timers(a, 1);
    cia_tod_tick(a, 1);
    kbd_send(a);
    if (a->dsk_end && a->cpu.cyc >= a->dsk_end) { a->dsk_end = 0; int_raise(a, 0x0002); }  // DSKBLK
    if (a->blt_end && a->cpu.cyc >= a->blt_end) { a->blt_end = 0; int_raise(a, 0x0040); }   // BLIT
    if (a->motor && a->selected && a->cpu.cyc >= a->next_index) {  // index pulse, five a second
        a->next_index = a->cpu.cyc + (unsigned long)(CPU_HZ / 5);
        cia_irq(a, 1, 0x10);
    }
    audio_catch_up(a);
}

static void recompile_now(amiga *a);

int amiga_run_frame(amiga *a, uint32_t *pixels, int16_t *audio) {
    m68k *z = &a->cpu;
    a->sample_count = 0;
    a->frame_start = a->frames * (unsigned long)FRAME_CYCLES;
    for (a->line = 0; a->line < LINES; a->line++) {
        begin_line(a);
        unsigned long end = a->line_start + LINE_CYCLES;
        unsigned long fetch_at = a->line_start + (unsigned long)a->ddfstrt * 2;
        while (z->cyc < end) {
            unsigned long t = end;
            if (a->cop_state != 2 && a->cop_time < t) t = a->cop_time;
            if (!a->fetch_done && fetch_at < t) t = fetch_at;
            if (z->cyc < t) run_cpu(a, t);
            if (!a->fetch_done && z->cyc >= fetch_at) fetch_line(a);
            while (a->cop_state != 2 && a->cop_time <= z->cyc && a->cop_time < end) copper_step(a);
            if (z->cyc >= end) break;
            if (t == end && z->cyc < end) run_cpu(a, end);
        }
        end_line(a);
    }
    a->frames++;
    // Code loaded, unpacked or changed since the last compile has run on
    // the interpreter: translate it too.
    if (a->native_wanted && a->frames >= a->next_compile &&
        (a->missed_count > a->compiled_missed + 64 || !a->native_ok ||
         (a->cpu.dirty_count && a->interp_steps > a->compiled_steps + 200000))) {
        recompile_now(a);
        a->next_compile = a->frames + 120;
    }
    memcpy(pixels, a->frame, sizeof a->frame);
    memcpy(audio, a->samples, sizeof(int16_t) * (size_t)a->sample_count);
    return a->sample_count;
}

// ---------------------------------------------------------------------------

static const struct { uint32_t bit; uint8_t code; } keymap[] = {
    {AMIGA_SPACE, 0x40}, {AMIGA_RETURN, 0x44}, {AMIGA_ESC, 0x45}, {AMIGA_F1, 0x50}, {AMIGA_F2, 0x51},
    {AMIGA_KEY1, 0x01}, {AMIGA_KEY2, 0x02},
};

void amiga_set_inputs(amiga *a, uint32_t bits) {
    uint32_t changed = bits ^ a->inputs;
    for (size_t i = 0; i < sizeof keymap / sizeof keymap[0]; i++) {
        if (!(changed & keymap[i].bit)) continue;
        int next = (a->kbd_tail + 1) % 32;
        if (next == a->kbd_head) break;
        a->kbd_queue[a->kbd_tail] = (uint8_t)(keymap[i].code | ((bits & keymap[i].bit) ? 0 : 0x80));
        a->kbd_tail = next;
    }
    a->inputs = bits;
}

amiga *amiga_create(const uint8_t *adf, long size, const char **error) {
    if (size != AMIGA_ADF) { *error = "The disk image should be an 880 KB .adf file"; return NULL; }
    amiga *a = (amiga *)calloc(1, sizeof *a);
    if (!a) { *error = "Out of memory"; return NULL; }
    a->chip = (uint8_t *)calloc(AMIGA_CHIP, 1);
    a->slow = (uint8_t *)calloc(AMIGA_SLOW, 1);
    a->adf = (uint8_t *)malloc(AMIGA_ADF);
    a->codemap = (uint8_t *)calloc((0x1000000 >> 3) + 8, 1);
    a->dirtymap = (uint8_t *)calloc((0x1000000 >> 3) + 8, 1);
    a->missed_cap = 1 << 18;
    a->missed = (uint32_t *)calloc((size_t)a->missed_cap, sizeof(uint32_t));
    if (!a->chip || !a->slow || !a->adf || !a->codemap || !a->dirtymap || !a->missed) { amiga_destroy(a); *error = "Out of memory"; return NULL; }
    memcpy(a->adf, adf, AMIGA_ADF);
    a->disk_in = 1;
    a->mfm_track = -1;
    m68k *z = &a->cpu;
    z->userdata = a;
    z->read8 = cpu_read8;
    z->read16 = cpu_read16;
    z->write8 = cpu_write8;
    z->write16 = cpu_write16;
    z->dirtymap = a->dirtymap;
    boot(a);
    return a;
}

void amiga_destroy(amiga *a) {
    if (!a) return;
    pg_native_free(&a->native);
    free(a->chip);
    free(a->slow);
    free(a->adf);
    free(a->codemap);
    free(a->dirtymap);
    free(a->missed);
    free(a->hints);
    free(a);
}

int amiga_take_missed(amiga *a, uint32_t *out, int max) {
    int c = 0;
    for (int i = 0; i < a->missed_cap && c < max; i++) if (a->missed[i]) out[c++] = a->missed[i] - 1;
    return c;
}

static int fetch_code(void *user, uint32_t addr) {
    amiga *a = (amiga *)user;
    if (!in_ram(addr) || !in_ram(addr + 1)) return -1;
    a->codemap[addr >> 3] |= (uint8_t)(3 << (addr & 7));
    if ((addr & 7) == 7) a->codemap[(addr + 1) >> 3] |= 1;
    uint8_t *m = ram_at(a, addr);
    return m[0] << 8 | m[1];
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static int recompile(amiga *a, const uint32_t *extra, int extra_count) {
    pg_native_free(&a->native);
    a->native_ok = 0;
    a->cpu.codemap_on = 0;
    memset(a->codemap, 0, (0x1000000 >> 3) + 8);
    memset(a->dirtymap, 0, (0x1000000 >> 3) + 8);
    a->code_changes += a->cpu.dirty_count != 0;
    a->cpu.dirty_count = 0;
    uint32_t *entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(extra_count + 1));
    if (!entries) return 0;
    int n = 0;
    if (in_ram(a->cpu.pc)) entries[n++] = a->cpu.pc;
    for (int i = 0; i < extra_count; i++) entries[n++] = extra[i];
    pg_m68k_config mc;
    memset(&mc, 0, sizeof mc);
    mc.fetch16 = fetch_code;
    mc.user = a;
    mc.entries = entries;
    mc.entry_count = n;
    mc.check_every_instruction = 1;  // stop where the interpreter would: the copper and beam stay in step
    mc.guard = 1;
    double t0 = now_ms();
    pg_recomp_result res;
    int rc = pg_m68k_recompile(&mc, &res);
    free(entries);
    double t1 = now_ms();
    if (rc) { snprintf(a->status, sizeof a->status, "Recompiler failed; using the interpreter"); return 0; }
    pg_native_hooks hooks = {(void *)hook_fallback, (void *)hook_bank, (void *)take_interrupts};
    rc = pg_native_build(&a->native, pg_m68krt_text, pg_m68k_prelude, res.source, &hooks);
    double t2 = now_ms();
    a->translated = res.instructions;
    free(res.source);
    if (rc) { snprintf(a->status, sizeof a->status, "Native build failed, using the interpreter: %s", a->native.error); return 0; }
    a->native_ok = 1;
    a->cpu.codemap_on = 1;
    a->compiles++;
    snprintf(a->status, sizeof a->status, "Recompiled %d 68000 instructions (%.0f ms) and compiled them (%.0f ms)",
             res.instructions, t1 - t0, t2 - t1);
    return 1;
}

// From memory as it is now: everything the interpreter has run, and the
// hints whose code is loaded and has run.
static void recompile_now(amiga *a) {
    uint32_t *e = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(a->nhints + a->missed_count + 1));
    if (!e) return;
    int c = 0;
    for (int i = 0; i < a->nhints; i++) {
        uint32_t h = a->hints[i];
        if (in_ram(h) && (a->ran_pages[h >> 11] >> ((h >> 8) & 7) & 1)) e[c++] = h;
    }
    for (int i = 0; i < a->missed_cap; i++) if (a->missed[i]) e[c++] = a->missed[i] - 1;
    recompile(a, e, c);
    free(e);
    a->compiled_missed = a->missed_count;
    a->compiled_steps = a->interp_steps;
}

// Turns on recompiled code. The hints (addresses from earlier runs) are used
// once their code has been loaded and run.
int amiga_recompile(amiga *a, const uint32_t *extra, int extra_count) {
    free(a->hints);
    a->hints = extra_count > 0 ? (uint32_t *)malloc(sizeof(uint32_t) * (size_t)extra_count) : NULL;
    a->nhints = a->hints ? extra_count : 0;
    if (a->hints) memcpy(a->hints, extra, sizeof(uint32_t) * (size_t)extra_count);
    a->native_wanted = 1;
    a->next_compile = a->frames + 1;
    snprintf(a->status, sizeof a->status, "Interpreter until the game's code has loaded");
    return 1;
}
