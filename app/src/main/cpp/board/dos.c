// DOS PC board. See dos.h.
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "dos.h"

#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../recomp/x86recomp.h"
#include "../third_party/font8x8/font8x8_basic.h"

// The CPU runs `speed` times as fast as a 4.77 MHz 8088 (s->speed: 1 for
// games written for the PC and Tandy, more for VGA-era games); the timers and
// the picture keep their real rates.
#define CPU_HZ (4772727.0 * s->speed)
#define LINE_CYCLES (304UL * (unsigned long)s->speed)
#define LINES 262
#define FRAME_CYCLES (LINE_CYCLES * LINES)
#define PIT_DIV (4UL * (unsigned long)s->speed)   // CPU cycles per PIT clock
#define TRAP_BASE 0xF1000u             // F000:1000 + 4 * vector: host services
#define TRAP_END (TRAP_BASE + 0x400u)
#define ENV_SEG 0x0070
#define PSP_SEG 0x0080
#define MEM_TOP 0xA000

static const uint32_t cga_rgb[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
};

static void logf_(dos *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void default_keymap(dos *s);
void dos_next_disk(dos *s);
#include <stdarg.h>
static void logf_(dos *s, const char *fmt, ...) {
    size_t n = strlen(s->log);
    if (n > sizeof s->log - 200) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s->log + n, sizeof s->log - n, fmt, ap);
    va_end(ap);
}

static inline uint32_t lin(uint16_t seg, uint16_t off) { return (((uint32_t)seg << 4) + off) & 0xFFFFF; }
static inline uint8_t m8(dos *s, uint32_t a) { return s->mem[a & 0xFFFFF]; }
static inline uint16_t m16(dos *s, uint32_t a) { return (uint16_t)(s->mem[a & 0xFFFFF] | s->mem[(a + 1) & 0xFFFFF] << 8); }
static inline void w8(dos *s, uint32_t a, uint8_t v) { s->mem[a & 0xFFFFF] = v; }
static inline void w16(dos *s, uint32_t a, uint16_t v) { w8(s, a, (uint8_t)v); w8(s, a + 1, (uint8_t)(v >> 8)); }

// ---------------------------------------------------------------------------
// Sound: Tandy 3-voice chip and the PC speaker, mixed at 48 kHz.

static int speaker_level(dos *s) {
    if ((s->port61 & 3) != 3) return 0;
    unsigned reload = s->pit_reload[2] ? s->pit_reload[2] : 65536;
    if (reload < 40) return 0;  // ultrasonic: silence
    unsigned long t = (s->cpu.cyc - s->pit_start[2]) / PIT_DIV;
    return (t % reload) < reload / 2 ? 6000 : -6000;
}

static void sound_catch_up(dos *s) {
    const double step = CPU_HZ / DOS_AUDIO_RATE;
    const double ticks_per_sample = 3579545.0 / 16.0 / DOS_AUDIO_RATE;
    while (s->sample_clock + step <= (double)s->cpu.cyc) {
        s->sample_clock += step;
        s->acc_n += 0;  // unused
        static double tick_acc;  // fractional PSG ticks (shared; only matters for pitch)
        tick_acc += ticks_per_sample;
        int n = (int)tick_acc;
        tick_acc -= n;
        int32_t sum = 0;
        for (int i = 0; i < n; i++) sum += pg_sn76489_tick(&s->psg);
        float in = (n ? (float)sum / (float)n : 0.0f) * 0.7f + (float)speaker_level(s);
        // AdLib: 3.58 MHz / 72 = 49.7 kHz, nearest sample.
        if (s->opl) {
            s->opl_phase += 3579545.0 / 72.0 / DOS_AUDIO_RATE;
            while (s->opl_phase >= 1.0) { s->opl_last = pg_opl2_step(s->opl); s->opl_phase -= 1.0; }
            in += (float)s->opl_last;
        }
        float out = in - s->dc_prev_in + 0.995f * s->dc_prev_out;
        s->dc_prev_in = in;
        s->dc_prev_out = out;
        if (out > 32767.0f) out = 32767.0f;
        if (out < -32768.0f) out = -32768.0f;
        if (s->sample_count < DOS_MAX_SAMPLES) s->samples[s->sample_count++] = (int16_t)out;
    }
}

// ---------------------------------------------------------------------------
// PIC and PIT

static int pic_pending(const dos *s) {
    uint8_t req = (uint8_t)(s->irr & ~s->imr);
    for (int n = 0; n < 8; n++) {
        if (s->isr & (1 << n)) return 0;  // equal or higher priority in service
        if (req & (1 << n)) return 1;
    }
    return 0;
}

static int irq_ack(x86 *z) {
    dos *s = (dos *)z->userdata;
    uint8_t req = (uint8_t)(s->irr & ~s->imr);
    for (int n = 0; n < 8; n++) {
        if (s->isr & (1 << n)) return -1;
        if (req & (1 << n)) {
            s->irr &= (uint8_t)~(1 << n);
            s->isr |= (uint8_t)(1 << n);
            return 8 + n;
        }
    }
    return -1;
}

static unsigned pit_period(const dos *s, int ch) { return s->pit_reload[ch] ? s->pit_reload[ch] : 65536; }

static uint16_t pit_count(dos *s, int ch) {
    unsigned reload = pit_period(s, ch);
    unsigned long t = (s->cpu.cyc - s->pit_start[ch]) / PIT_DIV;
    unsigned c = reload - (unsigned)(t % reload);
    if (s->pit_mode[ch] == 3) c = (c * 2) % reload;  // square wave counts down by two
    return (uint16_t)c;
}

static void pit_write(dos *s, int ch, uint8_t v) {
    int acc = s->pit_access[ch];
    if (acc == 1) s->pit_reload[ch] = (uint16_t)((s->pit_reload[ch] & 0xFF00) | v);
    else if (acc == 2) s->pit_reload[ch] = (uint16_t)((s->pit_reload[ch] & 0x00FF) | v << 8);
    else {
        if (!s->pit_lohi[ch]) { s->pit_reload[ch] = (uint16_t)((s->pit_reload[ch] & 0xFF00) | v); s->pit_lohi[ch] = 1; return; }
        s->pit_reload[ch] = (uint16_t)((s->pit_reload[ch] & 0x00FF) | v << 8);
        s->pit_lohi[ch] = 0;
    }
    if (ch == 2) sound_catch_up(s);
    s->pit_start[ch] = s->cpu.cyc;
    if (ch == 0) s->next_irq0 = s->cpu.cyc + (unsigned long)pit_period(s, 0) * PIT_DIV;
}

static uint8_t pit_read(dos *s, int ch) {
    uint16_t v = s->pit_latched[ch] ? s->pit_latch[ch] : pit_count(s, ch);
    int acc = s->pit_access[ch];
    if (acc == 1) { s->pit_latched[ch] = 0; return (uint8_t)v; }
    if (acc == 2) { s->pit_latched[ch] = 0; return (uint8_t)(v >> 8); }
    if (!s->pit_lohi[ch]) { s->pit_lohi[ch] = 1; if (!s->pit_latched[ch]) { s->pit_latch[ch] = v; s->pit_latched[ch] = 1; } return (uint8_t)v; }
    s->pit_lohi[ch] = 0;
    s->pit_latched[ch] = 0;
    return (uint8_t)(v >> 8);
}

// ---------------------------------------------------------------------------
// Ports

static uint8_t port_in(x86 *z, uint16_t p) {
    dos *s = (dos *)z->userdata;
    uint8_t vv;
    if (p != 0x3DA && pg_vga_in(&s->vga, p, &vv)) return vv;
    switch (p) {
    case 0x20: return s->isr;
    case 0x21: return s->imr;
    case 0x40: case 0x41: case 0x42: return pit_read(s, p - 0x40);
    case 0x60: return s->port60;
    case 0x61: return s->port61;
    case 0x62: return 0x00;
    case 0x201: {
        // Joystick A from the d-pad: one-shot axis timers, buttons active low.
        s->joy_reads++;
        if (s->no_joystick) return 0xFF;
        unsigned long t = z->cyc - s->joy_start;
        uint32_t in = s->prev_inputs;
        unsigned long xd = ((in & DOS_LEFT) ? 0 : (in & DOS_RIGHT) ? 5400 : 2750) * (unsigned long)s->speed;
        unsigned long yd = ((in & DOS_UP) ? 0 : (in & DOS_DOWN) ? 5400 : 2750) * (unsigned long)s->speed;
        uint8_t v = 0xF0;
        if (t < xd) v |= 1;
        if (t < yd) v |= 2;
        if (in & s->joy_fire) v &= (uint8_t)~0x10;
        return v;
    }
    case 0x3DA: {
        unsigned long t = (s->cpu.cyc - s->frame_start) % FRAME_CYCLES;
        int line = (int)(t / LINE_CYCLES), x = (int)(t % LINE_CYCLES);
        uint8_t v = 0;
        if (line >= 200 || x >= 256) v |= 0x01;
        // CGA: vertical retrace through the blanking; VGA: the sync pulse
        // only, a couple of lines (games time the whole frame from it).
        if (s->vga.active ? (line >= 220 && line < 223) : line >= 200) v |= 0x08;
        s->va_index = 0xFF;  // reading status resets the video array flip-flop
        s->vga.attr_flip = 0;  // and the attribute controller's
        return (uint8_t)(v | 0xF0);
    }
    case 0x3D5: return s->crtc[s->crtc_index & 31];
    case 0x388: case 0x389:
        if (!s->opl) return 0xFF;
        sound_catch_up(s);
        return pg_opl2_read(s->opl, 0);
    }
    return 0xFF;
}

static void port_out(x86 *z, uint16_t p, uint8_t v) {
    dos *s = (dos *)z->userdata;
    if (p >= 0x3C0 && p <= 0x3CF) { pg_vga_out(&s->vga, p, v); return; }
    if (p == 0x3D4 || p == 0x3D5) pg_vga_out(&s->vga, p, v);
    switch (p) {
    case 0x20:
        if (v & 0x10) { s->icw_step = 1; s->imr = 0; s->isr = 0; break; }
        if (v == 0x20) {
            for (int n = 0; n < 8; n++) if (s->isr & (1 << n)) { s->isr &= (uint8_t)~(1 << n); break; }
        } else if ((v & 0xF8) == 0x60) {
            s->isr &= (uint8_t)~(1 << (v & 7));
        }
        break;
    case 0x21:
        if (s->icw_step) { if (++s->icw_step > 3) s->icw_step = 0; break; }
        s->imr = v;
        break;
    case 0x40: case 0x41: case 0x42: pit_write(s, p - 0x40, v); break;
    case 0x43: {
        int ch = v >> 6;
        if (ch == 3) break;
        if (((v >> 4) & 3) == 0) { s->pit_latch[ch] = pit_count(s, ch); s->pit_latched[ch] = 1; break; }
        s->pit_access[ch] = (uint8_t)((v >> 4) & 3);
        s->pit_mode[ch] = (uint8_t)((v >> 1) & 7);
        s->pit_lohi[ch] = 0;
        break;
    }
    case 0x61:
        sound_catch_up(s);
        s->port61 = v;
        break;
    case 0xC0: case 0xC1: case 0xC2: case 0xC3: case 0xC4: case 0xC5: case 0xC6: case 0xC7:
        sound_catch_up(s);
        pg_sn76489_write(&s->psg, v);
        break;
    case 0x201: s->joy_start = z->cyc; break;
    case 0x388: case 0x389:
        if (s->opl) { sound_catch_up(s); pg_opl2_write(s->opl, p & 1, v); }
        break;
    case 0x3D4: s->crtc_index = v; break;
    case 0x3D5: s->crtc[s->crtc_index & 31] = v; break;
    case 0x3D8: s->mode_ctrl = v; break;
    case 0x3D9: s->color_sel = v; break;
    case 0x3DA: s->va_index = v; break;
    case 0x3DE: s->va[s->va_index & 31] = v; break;
    case 0x3DF: if (v != s->page_reg) logf_(s, "page register %02X\n", v); s->page_reg = v; break;
    }
}

static uint8_t vga_rd(x86 *z, uint32_t a) { return pg_vga_read(&((dos *)z->userdata)->vga, a - 0xA0000); }
static void vga_wr(x86 *z, uint32_t a, uint8_t v) { pg_vga_write(&((dos *)z->userdata)->vga, a - 0xA0000, v); }

// ---------------------------------------------------------------------------
// Keyboard

static void kbd_feed(dos *s) {
    if (s->keyq_head == s->keyq_tail || (s->irr & 2) || (s->isr & 2)) return;
    s->port60 = s->keyq[s->keyq_head];
    s->keyq_head = (s->keyq_head + 1) % DOS_KEYQ;
    s->irr |= 2;
}

void dos_key(dos *s, uint8_t sc) {
    int next = (s->keyq_tail + 1) % DOS_KEYQ;
    if (next == s->keyq_head) return;
    s->keyq[s->keyq_tail] = sc;
    s->keyq_tail = next;
}

static const char kbd_plain[0x3A] = {
    0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', 8, 9,
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', 13, 0, 'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' ',
};
static const char kbd_shift[0x3A] = {
    0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', 8, 9,
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', 13, 0, 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', 0, '*', 0, ' ',
};

// BIOS keyboard handler body (INT 9 calls it through a host trap).
static void kbd_store(dos *s, uint8_t sc) {
    uint8_t shift = m8(s, 0x417);
    int make = !(sc & 0x80);
    uint8_t code = sc & 0x7F;
    if (code == 0x2A || code == 0x36) { shift = make ? (shift | (code == 0x2A ? 2 : 1)) : (shift & (uint8_t)~(code == 0x2A ? 2 : 1)); w8(s, 0x417, shift); return; }
    if (code == 0x1D) { shift = make ? (shift | 4) : (shift & (uint8_t)~4); w8(s, 0x417, shift); return; }
    if (code == 0x38) { shift = make ? (shift | 8) : (shift & (uint8_t)~8); w8(s, 0x417, shift); return; }
    if (!make) return;
    uint8_t ascii = 0;
    if (code < 0x3A) ascii = (uint8_t)((shift & 3) ? kbd_shift[code] : kbd_plain[code]);
    if ((shift & 4) && ascii >= 'a' && ascii <= 'z') ascii = (uint8_t)(ascii - 'a' + 1);
    uint16_t head = m16(s, 0x41A), tail = m16(s, 0x41C);
    uint16_t next = (uint16_t)(tail + 2);
    if (next >= 0x3E) next = 0x1E;
    if (next == head) return;  // full
    w16(s, 0x400 + tail, (uint16_t)(code << 8 | ascii));
    w16(s, 0x41C, next);
}

static int kbd_peek(dos *s, uint16_t *key) {
    uint16_t head = m16(s, 0x41A), tail = m16(s, 0x41C);
    if (head == tail) return 0;
    *key = m16(s, 0x400 + head);
    return 1;
}
static void kbd_pop(dos *s) {
    uint16_t head = (uint16_t)(m16(s, 0x41A) + 2);
    if (head >= 0x3E) head = 0x1E;
    w16(s, 0x41A, head);
}

// ---------------------------------------------------------------------------
// Video

static void set_mode(dos *s, uint8_t mode) {
    int keep = mode & 0x80;
    mode &= 0x7F;
    s->mode = mode;
    w8(s, 0x449, mode);
    s->cpu.vga_on = (uint8_t)pg_vga_set_mode(&s->vga, mode);
    w16(s, 0x44A, (uint16_t)((mode == 2 || mode == 3 || mode == 7) ? 80 : 40));
    w16(s, 0x450, 0);
    for (int i = 0; i < 16; i++) s->va[0x10 + i] = (uint8_t)i;
    if (!keep) {
        if (mode <= 3) for (uint32_t a = 0; a < 0x4000; a += 2) { w8(s, 0xB8000 + a, ' '); w8(s, 0xB8001 + a, 7); }
        else memset(s->mem + 0xB8000, 0, 0x8000);
    }
    logf_(s, "video mode %02X\n", mode);
}

static void tty_out(dos *s, uint8_t ch) {
    int cols = m16(s, 0x44A) ? m16(s, 0x44A) : 80;
    int x = m8(s, 0x450), y = m8(s, 0x451);
    if (s->mode > 3) {
        // graphics: text output is not drawn
        return;
    }
    if (ch == 13) x = 0;
    else if (ch == 10) y++;
    else if (ch == 8) { if (x) x--; }
    else if (ch == 7) { }
    else {
        w8(s, 0xB8000 + (uint32_t)(y * cols + x) * 2, ch);
        if (++x >= cols) { x = 0; y++; }
    }
    if (y >= 25) {
        memmove(s->mem + 0xB8000, s->mem + 0xB8000 + cols * 2, (size_t)(cols * 2 * 24));
        for (int i = 0; i < cols; i++) { w8(s, 0xB8000 + (uint32_t)(24 * cols + i) * 2, ' '); w8(s, 0xB8001 + (uint32_t)(24 * cols + i) * 2, 7); }
        y = 24;
    }
    w8(s, 0x450, (uint8_t)x);
    w8(s, 0x451, (uint8_t)y);
}

static void render(dos *s) {
    uint32_t *fb = s->frame;
    if (s->vga.active) { pg_vga_render(&s->vga, fb, DOS_W, DOS_H); return; }
    const uint8_t *vram = s->mem + 0xB8000;
    if (s->mode <= 3) {
        int cols = (s->mode >= 2) ? 80 : 40;
        int cw = DOS_W / cols;  // 8 or 16 pixels... 80 cols: 8 wide; 40: 16 wide
        for (int row = 0; row < 25; row++) {
            for (int col = 0; col < cols; col++) {
                uint8_t ch = vram[(row * cols + col) * 2], at = vram[(row * cols + col) * 2 + 1];
                uint32_t fg = cga_rgb[at & 15], bg = cga_rgb[(at >> 4) & 7];
                const unsigned char *g = font8x8_basic[ch & 0x7F];
                for (int y = 0; y < 8; y++) {
                    int py = row * 8 + y;
                    for (int x = 0; x < cw; x++) {
                        int fx = x * 8 / cw;
                        fb[py * DOS_W + col * cw + x] = 0xFF000000u | (((g[y] >> fx) & 1) ? fg : bg);
                    }
                }
            }
        }
        return;
    }
    for (int y = 0; y < DOS_H; y++) {
        uint32_t *out = fb + y * DOS_W;
        if (s->mode == 9) {
            const uint8_t *row = vram + (y & 3) * 0x2000 + (y >> 2) * 160;
            for (int x = 0; x < 160; x++) {
                uint8_t b = row[x];
                uint32_t c0 = 0xFF000000u | cga_rgb[s->va[0x10 + (b >> 4)] & 15];
                uint32_t c1 = 0xFF000000u | cga_rgb[s->va[0x10 + (b & 15)] & 15];
                out[x * 4] = out[x * 4 + 1] = c0;
                out[x * 4 + 2] = out[x * 4 + 3] = c1;
            }
        } else if (s->mode == 8) {
            const uint8_t *row = vram + (y & 1) * 0x2000 + (y >> 1) * 80;
            for (int x = 0; x < 80; x++) {
                uint8_t b = row[x];
                uint32_t c0 = 0xFF000000u | cga_rgb[s->va[0x10 + (b >> 4)] & 15];
                uint32_t c1 = 0xFF000000u | cga_rgb[s->va[0x10 + (b & 15)] & 15];
                for (int i = 0; i < 4; i++) { out[x * 8 + i] = c0; out[x * 8 + 4 + i] = c1; }
            }
        } else if (s->mode == 4 || s->mode == 5) {
            const uint8_t *row = vram + (y & 1) * 0x2000 + (y >> 1) * 80;
            int pal = (s->color_sel & 0x20) ? 1 : 0, bright = (s->color_sel & 0x10) ? 8 : 0;
            static const uint8_t p0[4] = {0, 2, 4, 6}, p1[4] = {0, 3, 5, 7};
            for (int x = 0; x < 320; x++) {
                int v = (row[x >> 2] >> (6 - (x & 3) * 2)) & 3;
                int c = v ? ((pal ? p1[v] : p0[v]) | bright) : (s->color_sel & 15);
                out[x * 2] = out[x * 2 + 1] = 0xFF000000u | cga_rgb[c];
            }
        } else if (s->mode == 6) {
            const uint8_t *row = vram + (y & 1) * 0x2000 + (y >> 1) * 80;
            for (int x = 0; x < 640; x++) out[x] = ((row[x >> 3] >> (7 - (x & 7))) & 1) ? 0xFFFFFFFFu : 0xFF000000u;
        } else {
            for (int x = 0; x < DOS_W; x++) out[x] = 0xFF000000u;
        }
    }
}

// ---------------------------------------------------------------------------
// Files

// Finds a host name in dir matching name case-insensitively.
static int match_entry(const char *dir, const char *name, char *out, size_t outsz) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e;
    int found = 0;
    while ((e = readdir(d))) {
        if (!strcasecmp(e->d_name, name)) { snprintf(out, outsz, "%s", e->d_name); found = 1; break; }
    }
    closedir(d);
    return found;
}

// DOS path (ASCIIZ at a) to a host path under root. create: the last
// component may be new. Returns 0 if a directory along the way is missing.
static int host_path_in(dos *s, const char *base, uint32_t a, char *out, size_t outsz, int create, char *last_out);

// Looks in the game folder first, then in the disk currently "in the drive"
// (a subfolder holding a match or data disk).
static int host_path(dos *s, uint32_t a, char *out, size_t outsz, int create, char *last_out) {
    if (host_path_in(s, s->root, a, out, outsz, 0, last_out)) return 1;
    if (s->ndisks) {
        char base[600];
        snprintf(base, sizeof base, "%s/%s", s->root, s->disks[s->disk]);
        if (host_path_in(s, base, a, out, outsz, 0, last_out)) return 1;
    }
    return create ? host_path_in(s, s->root, a, out, outsz, 1, last_out) : 0;
}

static int host_path_in(dos *s, const char *base, uint32_t a, char *out, size_t outsz, int create, char *last_out) {
    char p[128];
    int n = 0;
    while (n < 127) { char c = (char)m8(s, a + (uint32_t)n); if (!c) break; p[n++] = c; }
    p[n] = 0;
    char *q = p;
    if (q[0] && q[1] == ':') q += 2;
    snprintf(out, outsz, "%s", base);
    char comp[128];
    while (*q) {
        while (*q == '\\' || *q == '/') q++;
        if (!*q) break;
        int k = 0;
        while (*q && *q != '\\' && *q != '/' && k < 127) comp[k++] = *q++;
        comp[k] = 0;
        // trim trailing spaces and dots that DOS ignores
        while (k && (comp[k - 1] == ' ')) comp[--k] = 0;
        if (!strcmp(comp, ".")) continue;
        if (!strcmp(comp, "..")) continue;
        int is_last = !*q || !q[strspn(q, "\\/")];
        char real[256];
        if (match_entry(out, comp, real, sizeof real)) {
            size_t len = strlen(out);
            snprintf(out + len, outsz - len, "/%s", real);
        } else if (is_last && create) {
            size_t len = strlen(out);
            snprintf(out + len, outsz - len, "/%s", comp);
        } else {
            return 0;
        }
        if (is_last && last_out) snprintf(last_out, 64, "%s", comp);
    }
    return 1;
}

static int alloc_handle(dos *s) {
    for (int h = 5; h < DOS_MAX_FILES; h++) if (!s->files[h]) return h;
    return -1;
}

static int wild_match(const char *pat, const char *name) {
    // DOS 8.3 matching: split both into base and extension.
    char pb[9] = "", pe[4] = "", nb[9] = "", ne[4] = "";
    const char *dot = strchr(pat, '.');
    snprintf(pb, sizeof pb, "%.*s", (int)(dot ? dot - pat : (long)strlen(pat)), pat);
    if (dot) snprintf(pe, sizeof pe, "%s", dot + 1);
    else snprintf(pe, sizeof pe, "%s", "*");
    if (!dot && !strchr(pat, '*') && !strchr(pat, '?')) pe[0] = 0;
    const char *nd = strchr(name, '.');
    snprintf(nb, sizeof nb, "%.*s", (int)(nd ? nd - name : (long)strlen(name)), name);
    if (nd) snprintf(ne, sizeof ne, "%s", nd + 1);
    for (int part = 0; part < 2; part++) {
        const char *p = part ? pe : pb, *n = part ? ne : nb;
        for (;;) {
            if (*p == '*') break;
            if (!*p) { if (*n) return 0; break; }
            if (*p != '?' && toupper((unsigned char)*p) != toupper((unsigned char)*n)) return 0;
            if (*n) n++;
            p++;
        }
    }
    return 1;
}

static int find_next(dos *s) {
    DIR *d = opendir(s->find_dir);
    if (!d) return 0;
    struct dirent *e;
    int i = 0, ok = 0;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        if (strlen(e->d_name) > 12) continue;
        if (!wild_match(s->find_pat, e->d_name)) continue;
        if (i++ < s->find_index) continue;
        char full[1024];
        snprintf(full, sizeof full, "%s/%s", s->find_dir, e->d_name);
        struct stat st;
        if (stat(full, &st)) continue;
        uint32_t dta = s->dta;
        w8(s, dta + 0x15, S_ISDIR(st.st_mode) ? 0x10 : 0x20);
        w16(s, dta + 0x16, 0);
        w16(s, dta + 0x18, (uint16_t)((10 << 9) | (1 << 5) | 1));
        w16(s, dta + 0x1A, (uint16_t)st.st_size);
        w16(s, dta + 0x1C, (uint16_t)(st.st_size >> 16));
        for (int k = 0; k < 13; k++) w8(s, dta + 0x1E + (uint32_t)k, 0);
        for (int k = 0; e->d_name[k] && k < 12; k++) w8(s, dta + 0x1E + (uint32_t)k, (uint8_t)toupper((unsigned char)e->d_name[k]));
        s->find_index++;
        ok = 1;
        break;
    }
    closedir(d);
    return ok;
}

// ---------------------------------------------------------------------------
// Memory blocks

static int blk_find(dos *s, uint16_t seg) {
    for (int i = 0; i < s->nblocks; i++) if (s->blocks[i].seg == seg && s->blocks[i].owner) return i;
    return -1;
}
static void blk_merge(dos *s) {
    for (int i = 0; i + 1 < s->nblocks;) {
        if (!s->blocks[i].owner && !s->blocks[i + 1].owner) {
            s->blocks[i].size = (uint16_t)(s->blocks[i].size + s->blocks[i + 1].size);
            memmove(&s->blocks[i + 1], &s->blocks[i + 2], sizeof(dos_block) * (size_t)(s->nblocks - i - 2));
            s->nblocks--;
        } else i++;
    }
}
static void blk_split(dos *s, int i, uint16_t size) {
    if (s->blocks[i].size == size || s->nblocks >= 64) return;
    memmove(&s->blocks[i + 2], &s->blocks[i + 1], sizeof(dos_block) * (size_t)(s->nblocks - i - 1));
    s->blocks[i + 1].seg = (uint16_t)(s->blocks[i].seg + size);
    s->blocks[i + 1].size = (uint16_t)(s->blocks[i].size - size);
    s->blocks[i + 1].owner = 0;
    s->blocks[i].size = size;
    s->nblocks++;
}
static int dos_alloc(dos *s, uint16_t paras, uint16_t *seg, uint16_t *largest) {
    uint16_t best = 0;
    for (int i = 0; i < s->nblocks; i++) {
        if (s->blocks[i].owner) continue;
        if (s->blocks[i].size >= paras) {
            blk_split(s, i, paras);
            s->blocks[i].owner = s->psp;
            *seg = s->blocks[i].seg;
            return 1;
        }
        if (s->blocks[i].size > best) best = s->blocks[i].size;
    }
    *largest = best;
    return 0;
}
static int dos_resize(dos *s, uint16_t seg, uint16_t paras, uint16_t *largest) {
    int i = blk_find(s, seg);
    if (i < 0) { *largest = 0; return 9; }
    if (paras <= s->blocks[i].size) { blk_split(s, i, paras); blk_merge(s); return 0; }
    uint32_t avail = s->blocks[i].size;
    if (i + 1 < s->nblocks && !s->blocks[i + 1].owner) avail += s->blocks[i + 1].size;
    if (paras > avail) { *largest = (uint16_t)avail; return 8; }
    blk_split(s, i + 1, (uint16_t)(paras - s->blocks[i].size));
    s->blocks[i].size = paras;
    memmove(&s->blocks[i + 1], &s->blocks[i + 2], sizeof(dos_block) * (size_t)(s->nblocks - i - 2));
    s->nblocks--;
    return 0;
}

// ---------------------------------------------------------------------------
// Host services (BIOS and DOS). Each runs as if inside the interrupt the
// program called; the caller pops the return frame.

#define AXr (z->r[AX])
#define AH (B8(z, 4))
#define AL (B8(z, 0))
#define BXr (z->r[BX])
#define CXr (z->r[CX])
#define DXr (z->r[DX])
#define DL (B8(z, 2))
#define DH (B8(z, 6))
#define BL (B8(z, 3))
#define BH (B8(z, 7))
#define CL (B8(z, 1))
#define CH (B8(z, 5))

static void set_cf(x86 *z, int on) { if (on) z->flags |= F_CF; else z->flags &= (uint16_t)~F_CF; }
static void set_zf(x86 *z, int on) { if (on) z->flags |= F_ZF; else z->flags &= (uint16_t)~F_ZF; }
static void dos_err(x86 *z, uint16_t code) { AXr = code; set_cf(z, 1); }

enum { HLE_DONE, HLE_WAIT, HLE_JUMP };  // JUMP: the service set CS:IP itself (EXEC)

static int int10(dos *s, x86 *z) {
    switch (AH) {
    case 0x00: set_mode(s, AL); break;
    case 0x01: break;
    case 0x02: w8(s, 0x450, DL); w8(s, 0x451, DH); break;
    case 0x03: DL = m8(s, 0x450); DH = m8(s, 0x451); CXr = 0x0607; break;
    case 0x05: break;
    case 0x06: case 0x07: {
        int cols = m16(s, 0x44A) ? m16(s, 0x44A) : 80;
        if (s->mode > 3) break;
        int lines = AL, top = CH, left = CL, bottom = DH, right = DL;
        if (right >= cols) right = cols - 1;
        if (bottom > 24) bottom = 24;
        int h = bottom - top + 1;
        if (!lines || lines > h) lines = h;
        for (int r = 0; r < h; r++) {
            int dst = AH == 6 ? top + r : bottom - r;
            int src = AH == 6 ? dst + lines : dst - lines;
            for (int c = left; c <= right; c++) {
                uint32_t d = 0xB8000 + (uint32_t)(dst * cols + c) * 2;
                if ((AH == 6 && src <= bottom) || (AH == 7 && src >= top)) {
                    uint32_t sa = 0xB8000 + (uint32_t)(src * cols + c) * 2;
                    w16(s, d, m16(s, sa));
                } else { w8(s, d, ' '); w8(s, d + 1, BH); }
            }
        }
        break;
    }
    case 0x08: {
        int cols = m16(s, 0x44A) ? m16(s, 0x44A) : 80;
        AXr = m16(s, 0xB8000 + (uint32_t)(m8(s, 0x451) * cols + m8(s, 0x450)) * 2);
        break;
    }
    case 0x09: case 0x0A: {
        if (s->mode > 3) break;
        int cols = m16(s, 0x44A) ? m16(s, 0x44A) : 80;
        uint32_t a = 0xB8000 + (uint32_t)(m8(s, 0x451) * cols + m8(s, 0x450)) * 2;
        for (int i = 0; i < CXr && a < 0xB8000 + 0x4000; i++, a += 2) { w8(s, a, AL); if (AH == 9) w8(s, a + 1, BL); }
        break;
    }
    case 0x0B: if (BH == 0) s->color_sel = (uint8_t)((s->color_sel & 0xF0) | (BL & 15)); else s->color_sel = (uint8_t)((s->color_sel & ~0x20) | (BL & 1 ? 0x20 : 0)); break;
    case 0x0E: tty_out(s, AL); break;
    case 0x0F: AL = s->mode; AH = (uint8_t)(m16(s, 0x44A) ? m16(s, 0x44A) : 80); BH = 0; break;
    case 0x10: {
        pg_vga *v = &s->vga;
        uint32_t a = lin(z->sreg[ES], DXr);
        switch (AL) {
        case 0x00: s->va[0x10 + (BL & 15)] = BH; v->attr[BL & 31] = BH; break;
        case 0x01: v->attr[0x11] = BH; break;
        case 0x02:
            for (int i = 0; i < 16; i++) { s->va[0x10 + i] = m8(s, a + (uint32_t)i); v->attr[i] = m8(s, a + (uint32_t)i); }
            v->attr[0x11] = m8(s, a + 16);
            break;
        case 0x03: break;
        case 0x07: BH = v->attr[BL & 31]; break;
        case 0x08: BH = v->attr[0x11]; break;
        case 0x09: for (int i = 0; i < 16; i++) w8(s, a + (uint32_t)i, v->attr[i]); w8(s, a + 16, v->attr[0x11]); break;
        case 0x10: v->dac[BL][0] = DH & 63; v->dac[BL][1] = CH & 63; v->dac[BL][2] = CL & 63; break;
        case 0x12:
            for (int i = 0; i < CXr; i++)
                for (int c = 0; c < 3; c++) v->dac[(BXr + i) & 255][c] = m8(s, a + (uint32_t)(i * 3 + c)) & 63;
            break;
        case 0x13: break;
        case 0x15: DH = v->dac[BL][0]; CH = v->dac[BL][1]; CL = v->dac[BL][2]; break;
        case 0x17:
            for (int i = 0; i < CXr; i++)
                for (int c = 0; c < 3; c++) w8(s, a + (uint32_t)(i * 3 + c), v->dac[(BXr + i) & 255][c]);
            break;
        case 0x1A: BL = 0; BH = 0; break;
        default: logf_(s, "int10 10 AL=%02X\n", AL); break;
        }
        break;
    }
    case 0x1A: if (AL == 0) { AL = 0x1A; BXr = 0x0008; } break;           // VGA with colour monitor
    case 0x12: if (BL == 0x10) { BH = 0; BL = 3; CXr = 0x0009; } logf_(s, "int10 12 BL=%02X\n", BL); break;
    case 0x11: case 0x1B: case 0x1C: logf_(s, "int10 %02X AL=%02X\n", AH, AL); break;
    case 0x13: {
        uint32_t a = lin(z->sreg[ES], z->r[BP]);
        w8(s, 0x450, DL); w8(s, 0x451, DH);
        for (int i = 0; i < CXr; i++) { tty_out(s, m8(s, a)); a += (AL & 2) ? 2 : 1; }
        break;
    }
    default: logf_(s, "int10 %02X\n", AH); break;
    }
    return HLE_DONE;
}

static int int16(dos *s, x86 *z) {
    uint16_t k;
    s->stat16[AH]++;
    switch (AH) {
    case 0x00: case 0x10:
        if (!kbd_peek(s, &k)) return HLE_WAIT;
        kbd_pop(s);
        AXr = k;
        break;
    case 0x01: case 0x11:
        if (kbd_peek(s, &k)) { AXr = k; set_zf(z, 0); } else set_zf(z, 1);
        z->cyc += 400;  // polling loops: let time pass
        break;
    case 0x02: case 0x12: AL = m8(s, 0x417); break;
    }
    return HLE_DONE;
}

// DOS character input: an extended key comes back as 0, then its scan code.
static int dos_getc(dos *s, uint8_t *out) {
    uint16_t k;
    if (s->pending_scan) { *out = s->pending_scan; s->pending_scan = 0; return 1; }
    if (!kbd_peek(s, &k)) return 0;
    kbd_pop(s);
    *out = (uint8_t)k;
    if (!(uint8_t)k) s->pending_scan = (uint8_t)(k >> 8);
    return 1;
}


// ---------------------------------------------------------------------------
// EXEC (INT 21h AH=4B00) and program termination. The child gets the largest
// free block; the parent's stack (holding the INT 21h return frame) is kept
// and resumed when the child exits.

static int exec_program(dos *s, x86 *z) {
    char path[1024];
    if (s->exec_depth >= 4) return 4;
    if (!host_path(s, lin(z->sreg[DS], DXr), path, sizeof path, 0, NULL)) return 2;
    FILE *f = fopen(path, "rb");
    if (!f) return 2;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *img = (uint8_t *)malloc((size_t)size + 1);
    if (!img || fread(img, 1, (size_t)size, f) != (size_t)size) { fclose(f); free(img); return 11; }
    fclose(f);
    // The child's environment: the parent's (or the one asked for) with the
    // child's own path after it, which programs use to find their own file.
    uint32_t pbl = lin(z->sreg[ES], BXr);
    uint16_t src_env = m16(s, pbl) ? m16(s, pbl) : m16(s, (uint32_t)s->psp * 16 + 0x2C);
    uint32_t se = (uint32_t)src_env * 16, n = 0;
    while (n < 0x7F00 && !(m8(s, se + n) == 0 && m8(s, se + n + 1) == 0)) n++;
    n += 2;
    char name[128];
    {
        uint32_t na = lin(z->sreg[DS], DXr);
        int k = 0;
        char raw[96];
        while (k < 95 && m8(s, na + (uint32_t)k)) { raw[k] = (char)toupper(m8(s, na + (uint32_t)k)); k++; }
        raw[k] = 0;
        if (raw[0] && raw[1] == ':') snprintf(name, sizeof name, "%s", raw);
        else snprintf(name, sizeof name, "C:\\%s", raw[0] == '\\' ? raw + 1 : raw);
    }
    uint16_t env_seg = 0, largest = 0, seg = 0;
    if (!dos_alloc(s, (uint16_t)((n + 2 + strlen(name) + 1 + 15) / 16), &env_seg, &largest)) { free(img); return 8; }
    for (uint32_t i = 0; i < n; i++) w8(s, (uint32_t)env_seg * 16 + i, m8(s, se + i));
    w16(s, (uint32_t)env_seg * 16 + n, 1);
    for (size_t i = 0; i <= strlen(name); i++) w8(s, (uint32_t)env_seg * 16 + n + 2 + (uint32_t)i, (uint8_t)name[i]);
    dos_alloc(s, 0xFFFF, &seg, &largest);
    if (largest < 0x20 || !dos_alloc(s, largest, &seg, &largest)) { free(img); return 8; }
    int bi = blk_find(s, seg);
    uint16_t psp = seg, load = (uint16_t)(seg + 0x10), top = (uint16_t)(seg + largest);
    uint32_t pb = lin(z->sreg[ES], BXr);
    uint16_t cs, ip, ss, sp;
    if (size > 28 && img[0] == 'M' && img[1] == 'Z') {
        uint16_t h[14];
        for (int i = 0; i < 14; i++) h[i] = (uint16_t)(img[i * 2] | img[i * 2 + 1] << 8);
        long total = (long)(h[2] - (h[1] ? 1 : 0)) * 512 + h[1];
        long hdr = (long)h[4] * 16;
        if (total > size) total = size;
        long body = total - hdr;
        if (body <= 0 || (uint32_t)load * 16 + (uint32_t)body > (uint32_t)top * 16) { free(img); s->blocks[bi].owner = 0; blk_merge(s); return 8; }
        memcpy(s->mem + (uint32_t)load * 16, img + hdr, (size_t)body);
        for (int i = 0; i < h[3]; i++) {
            long r = h[12] + i * 4;
            if (r + 4 > size) break;
            uint16_t off = (uint16_t)(img[r] | img[r + 1] << 8), sg = (uint16_t)(img[r + 2] | img[r + 3] << 8);
            uint32_t a = lin((uint16_t)(load + sg), off);
            w16(s, a, (uint16_t)(m16(s, a) + load));
        }
        ss = (uint16_t)(load + h[7]); sp = h[8];
        cs = (uint16_t)(load + h[11]); ip = h[10];
    } else {
        long n = size > 0xFF00 ? 0xFF00 : size;
        memcpy(s->mem + (uint32_t)psp * 16 + 0x100, img, (size_t)n);
        cs = ss = psp; ip = 0x100; sp = 0xFFFE;
        w16(s, (uint32_t)psp * 16 + 0xFFFE, 0);
    }
    free(img);
    s->blocks[bi].owner = psp;
    { int ei = blk_find(s, env_seg); if (ei >= 0) s->blocks[ei].owner = psp; }
    // PSP: like the first program's, with the parent's environment unless
    // the parameter block names one, and its command tail.
    uint32_t p = (uint32_t)psp * 16;
    memset(s->mem + p, 0, 0x100);
    uint16_t env = env_seg;
    w8(s, p, 0xCD); w8(s, p + 1, 0x20);
    w16(s, p + 2, top);
    w16(s, p + 0x16, s->psp);
    w16(s, p + 0x2C, env);
    w8(s, p + 0x50, 0xCD); w8(s, p + 0x51, 0x21); w8(s, p + 0x52, 0xCB);
    for (int i = 0; i < 20; i++) w8(s, p + 0x18 + (uint32_t)i, i < 5 ? (uint8_t)i : 0xFF);
    w16(s, p + 0x32, 20); w16(s, p + 0x34, 0x18); w16(s, p + 0x36, psp);
    uint32_t tail = lin(m16(s, pb + 4), m16(s, pb + 2));
    for (int i = 0; i < 128; i++) w8(s, p + 0x80 + (uint32_t)i, m8(s, tail + (uint32_t)i));
    if (m8(s, p + 0x80) > 126) { w8(s, p + 0x80, 0); w8(s, p + 0x81, 13); }
    exec_frame *e = &s->exec_stack[s->exec_depth++];
    e->psp = s->psp; e->ss = z->sreg[SS]; e->sp = z->r[SP]; e->dta = s->dta;
    logf_(s, "exec %s at %04X\n", path, psp);
    s->psp = psp;
    s->dta = p + 0x80;
    z->sreg[CS] = cs; z->ip = ip;
    z->sreg[SS] = ss; z->r[SP] = sp;
    z->sreg[DS] = z->sreg[ES] = psp;
    AXr = 0; BXr = 0;
    z->flags |= F_IF;
    return 0;
}

// Ends the running program: back to the parent after an EXEC, else the end.
static int terminate(dos *s, x86 *z, uint8_t code, int resident) {
    if (!s->exec_depth) { s->exited = 1; z->halted = 1; logf_(s, "exit %d\n", code); return HLE_DONE; }
    uint16_t child = s->psp;
    if (!resident) {
        for (int i = 0; i < s->nblocks; i++) if (s->blocks[i].owner == child) s->blocks[i].owner = 0;
        blk_merge(s);
    }
    exec_frame *e = &s->exec_stack[--s->exec_depth];
    s->psp = e->psp;
    s->dta = e->dta;
    z->sreg[SS] = e->ss;
    z->r[SP] = e->sp;
    s->ret_code = (uint16_t)(code | (resident ? 0x300 : 0));
    logf_(s, "child exit %d\n", code);
    set_cf(z, 0);
    return HLE_DONE;  // the trap returns through the parent's INT 21h frame
}

static int int21(dos *s, x86 *z) {
    uint16_t k;
    s->stat21[AH]++;
    set_cf(z, 0);
    switch (AH) {
    case 0x00: return terminate(s, z, 0, 0);
    case 0x01: case 0x07: case 0x08: {
        uint8_t c;
        if (!dos_getc(s, &c)) return HLE_WAIT;
        AL = c;
        if (AH == 0x01) tty_out(s, AL);
        break;
    }
    case 0x02: tty_out(s, DL); break;
    case 0x06:
        if (DL == 0xFF) {
            uint8_t c;
            if (dos_getc(s, &c)) { AL = c; set_zf(z, 0); } else { AL = 0; set_zf(z, 1); }
            z->cyc += 400;
        } else tty_out(s, DL);
        break;
    case 0x09: {
        uint32_t a = lin(z->sreg[DS], DXr);
        for (int i = 0; i < 4096 && m8(s, a) != '$'; i++, a++) tty_out(s, m8(s, a));
        break;
    }
    case 0x0B: AL = (s->pending_scan || kbd_peek(s, &k)) ? 0xFF : 0x00; z->cyc += 400; break;
    case 0x0C:
        w16(s, 0x41A, m16(s, 0x41C));
        if (AL == 0x01 || AL == 0x06 || AL == 0x07 || AL == 0x08) { AH = AL; return int21(s, z); }
        break;
    case 0x0D: break;
    case 0x0E: logf_(s, "select drive %d\n", DL); AL = 3; break;
    case 0x19: AL = 2; break;
    case 0x1A: s->dta = lin(z->sreg[DS], DXr); break;
    case 0x25: w16(s, (uint32_t)AL * 4, DXr); w16(s, (uint32_t)AL * 4 + 2, z->sreg[DS]); break;
    case 0x29: AL = 0; break;
    case 0x2A: { time_t t = time(0); struct tm *tm = localtime(&t); CXr = (uint16_t)(tm->tm_year + 1900); DH = (uint8_t)(tm->tm_mon + 1); DL = (uint8_t)tm->tm_mday; AL = (uint8_t)tm->tm_wday; break; }
    case 0x2C: {
        uint32_t ticks = m16(s, 0x46C) | (uint32_t)m16(s, 0x46E) << 16;
        uint32_t cs = (uint32_t)((double)ticks * 100.0 / 18.2065);
        CH = (uint8_t)(cs / 360000 % 24); CL = (uint8_t)(cs / 6000 % 60); DH = (uint8_t)(cs / 100 % 60); DL = (uint8_t)(cs % 100);
        break;
    }
    case 0x2F: z->sreg[ES] = (uint16_t)(s->dta >> 4); BXr = (uint16_t)(s->dta & 15); break;
    case 0x30: AXr = 0x1E03; BXr = 0; CXr = 0; break;  // DOS 3.30
    case 0x33: if (AL == 0) DL = 0; break;
    case 0x35: BXr = m16(s, (uint32_t)AL * 4); z->sreg[ES] = m16(s, (uint32_t)AL * 4 + 2); break;
    case 0x36: AXr = 4; BXr = 8000; CXr = 512; DXr = 16000; break;
    case 0x38: { uint32_t a = lin(z->sreg[DS], DXr); for (int i = 0; i < 34; i++) w8(s, a + (uint32_t)i, 0); w8(s, a + 2, '$'); w8(s, a + 7, ','); w8(s, a + 9, '.'); BXr = 1; break; }
    case 0x3B: {
        char raw[64]; int n = 0;
        while (n < 63 && m8(s, lin(z->sreg[DS], DXr) + (uint32_t)n)) { raw[n] = (char)m8(s, lin(z->sreg[DS], DXr) + (uint32_t)n); n++; }
        raw[n] = 0;
        logf_(s, "chdir %s\n", raw);
        break;
    }
    case 0x3C: case 0x3D: {
        char path[1024];
        int h = alloc_handle(s);
        if (h < 0) { dos_err(z, 4); break; }
        if (!host_path(s, lin(z->sreg[DS], DXr), path, sizeof path, AH == 0x3C, NULL)) {
            char raw[64]; int n = 0;
            while (n < 63 && m8(s, lin(z->sreg[DS], DXr) + (uint32_t)n)) { raw[n] = (char)m8(s, lin(z->sreg[DS], DXr) + (uint32_t)n); n++; }
            raw[n] = 0;
            logf_(s, "open failed: %s\n", raw);
            dos_err(z, AH == 0x3C ? 3 : 2);
            break;
        }
        const char *mode = AH == 0x3C ? "w+b" : ((AL & 3) == 0 ? "rb" : "r+b");
        FILE *f = fopen(path, mode);
        if (!f && AH == 0x3D && (AL & 3)) f = fopen(path, "rb");
        if (!f) { dos_err(z, AH == 0x3C ? 5 : 2); break; }
        s->files[h] = f;
        AXr = (uint16_t)h;
        break;
    }
    case 0x3E:
        if (BXr < 5) break;
        if (BXr >= DOS_MAX_FILES || !s->files[BXr]) { dos_err(z, 6); break; }
        fclose(s->files[BXr]);
        s->files[BXr] = NULL;
        break;
    case 0x3F: {
        if (BXr == 0) {  // stdin: one line from the keyboard is overkill; give a key
            if (!kbd_peek(s, &k)) return HLE_WAIT;
            kbd_pop(s);
            w8(s, lin(z->sreg[DS], DXr), (uint8_t)k);
            AXr = 1;
            break;
        }
        if (BXr >= DOS_MAX_FILES || !s->files[BXr]) { dos_err(z, 6); break; }
        uint32_t a = lin(z->sreg[DS], DXr);
        size_t want = CXr, got = 0;
        uint8_t buf[4096];
        while (got < want) {
            size_t chunk = want - got > sizeof buf ? sizeof buf : want - got;
            size_t n = fread(buf, 1, chunk, s->files[BXr]);
            for (size_t i = 0; i < n; i++) w8(s, a + (uint32_t)(got + i), buf[i]);
            got += n;
            if (n < chunk) break;
        }
        AXr = (uint16_t)got;
        z->cyc += got / 4;
        break;
    }
    case 0x40: {
        uint32_t a = lin(z->sreg[DS], DXr);
        if (BXr == 1 || BXr == 2) { for (int i = 0; i < CXr; i++) tty_out(s, m8(s, a + (uint32_t)i)); AXr = CXr; break; }
        if (BXr < 5) { AXr = CXr; break; }
        if (BXr >= DOS_MAX_FILES || !s->files[BXr]) { dos_err(z, 6); break; }
        if (CXr == 0) { long pos = ftell(s->files[BXr]); if (ftruncate(fileno(s->files[BXr]), pos)) {} AXr = 0; break; }
        size_t n = 0;
        for (; n < CXr; n++) if (fputc(m8(s, a + (uint32_t)n), s->files[BXr]) == EOF) break;
        fflush(s->files[BXr]);
        AXr = (uint16_t)n;
        break;
    }
    case 0x41: {
        char path[1024];
        if (!host_path(s, lin(z->sreg[DS], DXr), path, sizeof path, 0, NULL) || remove(path)) dos_err(z, 2);
        break;
    }
    case 0x42: {
        if (BXr >= DOS_MAX_FILES || !s->files[BXr]) { if (BXr < 5) { AXr = 0; DXr = 0; break; } dos_err(z, 6); break; }
        long off = (long)(int32_t)((uint32_t)CXr << 16 | DXr);
        int wh = AL == 0 ? SEEK_SET : AL == 1 ? SEEK_CUR : SEEK_END;
        if (fseek(s->files[BXr], off, wh)) { dos_err(z, 25); break; }
        long pos = ftell(s->files[BXr]);
        AXr = (uint16_t)pos;
        DXr = (uint16_t)(pos >> 16);
        break;
    }
    case 0x43: {
        char path[1024];
        if (!host_path(s, lin(z->sreg[DS], DXr), path, sizeof path, 0, NULL)) { dos_err(z, 2); break; }
        struct stat st;
        if (stat(path, &st)) { dos_err(z, 2); break; }
        if (AL == 0) CXr = S_ISDIR(st.st_mode) ? 0x10 : 0x20;
        break;
    }
    case 0x44:
        if (AL == 0x00) { DXr = BXr < 5 ? (BXr == 0 ? 0x80D1 : BXr == 1 || BXr == 2 ? 0x80D2 : 0x80C0) : 0x0002; if (BXr >= 5 && (BXr >= DOS_MAX_FILES || !s->files[BXr])) dos_err(z, 6); }
        else if (AL == 0x01) { }
        else if (AL == 0x08) AXr = 1;
        else if (AL == 0x09) DXr = 0;
        else if (AL == 0x06 || AL == 0x07) AL = 0xFF;
        else dos_err(z, 1);
        break;
    case 0x47: w8(s, lin(z->sreg[DS], z->r[SI]), 0); break;
    case 0x48: {
        uint16_t seg = 0, largest = 0;
        if (dos_alloc(s, BXr, &seg, &largest)) AXr = seg;
        else { BXr = largest; dos_err(z, 8); }
        break;
    }
    case 0x49: {
        int i = blk_find(s, z->sreg[ES]);
        if (i < 0) { dos_err(z, 9); break; }
        s->blocks[i].owner = 0;
        blk_merge(s);
        break;
    }
    case 0x4A: {
        uint16_t largest = 0;
        int e = dos_resize(s, z->sreg[ES], BXr, &largest);
        if (e) { BXr = largest; dos_err(z, (uint16_t)e); }
        break;
    }
    case 0x4B: {
        if (AL != 0) { logf_(s, "exec %02X refused\n", AL); dos_err(z, 1); break; }
        int e = exec_program(s, z);
        if (e) { logf_(s, "exec failed %d\n", e); dos_err(z, (uint16_t)e); break; }
        return HLE_JUMP;
    }
    case 0x4C: return terminate(s, z, AL, 0);
    case 0x31: return terminate(s, z, AL, 1);
    case 0x4D: AXr = s->ret_code; s->ret_code = 0; break;
    case 0x4E: {
        char path[1024], last[64] = "";
        uint32_t a = lin(z->sreg[DS], DXr);
        // directory part
        char raw[128]; int n = 0;
        while (n < 127 && m8(s, a + (uint32_t)n)) { raw[n] = (char)m8(s, a + (uint32_t)n); n++; }
        raw[n] = 0;
        char *slash = strrchr(raw, '\\');
        if (!slash) slash = strrchr(raw, ':');
        const char *pat = slash ? slash + 1 : raw;
        snprintf(s->find_pat, sizeof s->find_pat, "%s", pat);
        if (slash) {
            char dirpart[128];
            snprintf(dirpart, sizeof dirpart, "%.*s", (int)(slash - raw), raw);
            // write the directory into scratch memory to reuse host_path
            uint32_t scratch = 0x500;
            for (int i = 0; dirpart[i]; i++) w8(s, scratch + (uint32_t)i, (uint8_t)dirpart[i]);
            w8(s, scratch + (uint32_t)strlen(dirpart), 0);
            if (!host_path(s, scratch, path, sizeof path, 0, last)) { dos_err(z, 3); break; }
        } else snprintf(path, sizeof path, "%s", s->root);
        snprintf(s->find_dir, sizeof s->find_dir, "%s", path);
        s->find_index = 0;
        if (!find_next(s)) dos_err(z, 18);
        break;
    }
    case 0x4F: if (!find_next(s)) dos_err(z, 18); break;
    case 0x50: s->psp = BXr; break;
    case 0x51: case 0x62: BXr = s->psp; break;
    case 0x54: AL = 0; break;
    case 0x56: {
        char a[1024], b[1024];
        if (!host_path(s, lin(z->sreg[DS], DXr), a, sizeof a, 0, NULL) || !host_path(s, lin(z->sreg[ES], z->r[DI]), b, sizeof b, 1, NULL) || rename(a, b)) dos_err(z, 2);
        break;
    }
    case 0x57: if (AL == 0) { CXr = 0; DXr = (uint16_t)((10 << 9) | (1 << 5) | 1); } break;
    case 0x59: AXr = s->last_error; BXr = 0; CXr = 0; break;
    default:
        logf_(s, "int21 %02X AL=%02X\n", AH, AL);
        dos_err(z, 1);
        break;
    }
    if (z->flags & F_CF) s->last_error = (uint8_t)AXr;
    return HLE_DONE;
}

static int hle_(dos *s, int n);
static int hle(dos *s, int n) {
    x86 *z = &s->cpu;
    s->hle_calls++;
    if (s->trace_hle) {
        fprintf(stderr, "int %02X AX=%04X BX=%04X CX=%04X DX=%04X DS=%04X ES=%04X from %04X:%04X\n", n, AXr, BXr, CXr, DXr, z->sreg[DS], z->sreg[ES],
                m16(s, lin(z->sreg[SS], (uint16_t)(z->r[SP] + 2))), m16(s, lin(z->sreg[SS], z->r[SP])));
        int r = hle_(s, n);
        fprintf(stderr, "   -> AX=%04X BX=%04X CX=%04X DX=%04X CF=%d\n", AXr, BXr, CXr, DXr, z->flags & 1);
        return r;
    }
    return hle_(s, n);
}

static int hle_(dos *s, int n) {
    x86 *z = &s->cpu;
    switch (n) {
    case 0x10: return int10(s, z);
    case 0x11: AXr = 0x0021; break;      // 80x25 colour, no floppies of note
    case 0x12: AXr = 640; break;
    case 0x13: AH = 0x80; set_cf(z, 1); break;
    case 0x15: AH = 0x86; set_cf(z, 1); break;
    case 0x16: return int16(s, z);
    case 0x1A:
        if (AH == 0) { DXr = m16(s, 0x46C); CXr = m16(s, 0x46E); AL = 0; }
        break;
    case 0x20: return terminate(s, z, 0, 0);
    case 0x21: return int21(s, z);
    case 0x2F: break;
    case 0x33: AXr = 0; break;           // no mouse
    case 0xF0: kbd_store(s, AL); break;  // from our INT 9 handler
    default: if (n != 0x1C && n != 0x08 && n != 0x09) logf_(s, "int %02X AX=%04X\n", n, AXr); break;
    }
    return HLE_DONE;
}

// Runs the host service for the trap at CS:IP, then returns like IRET with
// the service's CF and ZF.
static void do_trap(dos *s) {
    x86 *z = &s->cpu;
    uint32_t a = lin(z->sreg[CS], z->ip);
    int n = (int)((a - TRAP_BASE) / 4);
    z->cyc += 40;
    int r = hle(s, n);
    if (r == HLE_JUMP) return;
    if (r == HLE_WAIT) {
        // Wait the way the BIOS does: interrupts on, try again later.
        z->flags |= F_IF;
        z->cyc += 300;
        return;
    }
    uint16_t result = z->flags;
    z->ip = pop16(z);
    z->sreg[CS] = pop16(z);
    uint16_t f = pop16(z);
    load_flags(z, (uint16_t)((f & ~(F_CF | F_ZF)) | (result & (F_CF | F_ZF))));
}

static int at_trap(const dos *s) {
    uint32_t a = lin(s->cpu.sreg[CS], s->cpu.ip);
    return a >= TRAP_BASE && a < TRAP_END;
}

// ---------------------------------------------------------------------------
// Recompiled-code hooks and CPU slices

static void missed_add(dos *s, uint32_t key) {
    if (s->missed_count * 2 >= s->missed_cap) return;
    uint32_t h = (key * 2654435761u) & (uint32_t)(s->missed_cap - 1);
    while (s->missed[h] && s->missed[h] != key + 1) h = (h + 1) & (uint32_t)(s->missed_cap - 1);
    if (!s->missed[h]) {
        s->missed[h] = key + 1;
        s->missed_count++;
        uint32_t a = lin((uint16_t)(key >> 16), (uint16_t)key);
        s->ran_pages[a >> 11] |= (uint8_t)(1 << ((a >> 8) & 7));
    }
}

static void step(dos *s) {
    x86 *z = &s->cpu;
    if (s->trace > 0) {
        s->trace--;
        fprintf(stderr, "%04X:%04X DS=%04X ES=%04X SS=%04X AX=%04X BX=%04X CX=%04X DX=%04X SI=%04X DI=%04X SP=%04X F=%04X\n", z->sreg[CS], z->ip, z->sreg[DS], z->sreg[ES], z->sreg[SS], z->r[AX], z->r[BX],
                z->r[CX], z->r[DX], z->r[SI], z->r[DI], z->r[SP], z->flags);
    }
    if (at_trap(s)) { do_trap(s); return; }
    if (z->halted) { z->cyc += 20; return; }
    x86_exec(z);
}

// Code the recompiler may use: the program image, or with dynamic code any
// conventional memory above the BIOS data (what's there when it compiles).
static int code_ok(const dos *s, uint32_t a) {
    if (s->dyn) return a >= 0x600 && a < 0xA0000;
    return a >= s->code_lo && a < s->code_hi;
}

static void hook_fallback(x86 *z) {
    dos *s = (dos *)z->userdata;
    if (!at_trap(s) && !z->halted) {
        s->interp_steps++;
        uint32_t a = lin(z->sreg[CS], z->ip);
        if (code_ok(s, a)) missed_add(s, (uint32_t)z->sreg[CS] << 16 | z->ip);
    }
    step(s);
}
static int hook_bank(x86 *z) { (void)z; return 0; }
static void hook_irq(x86 *z) { x86_take_interrupts(z); }

typedef void (*x86_run_fn)(x86 *z, unsigned long until);

static void run_cpu(dos *s, unsigned long until) {
    x86 *z = &s->cpu;
    if (s->native_ok) {
        ((x86_run_fn)s->native.run)(z, until);
        return;
    }
    if (z->cyc < until) x86_take_interrupts(z);
    if (s->dyn) {
        while (z->cyc < until && !s->exited) {
            if (!at_trap(s) && !z->halted) {
                uint32_t a = lin(z->sreg[CS], z->ip);
                if (code_ok(s, a)) missed_add(s, (uint32_t)z->sreg[CS] << 16 | z->ip);
                s->interp_steps++;
            }
            step(s);
        }
        return;
    }
    while (z->cyc < until && !s->exited) step(s);
}

// ---------------------------------------------------------------------------

static const uint8_t int8_code[] = {
    0x50, 0x1E, 0x31, 0xC0, 0x8E, 0xD8, 0xFF, 0x06, 0x6C, 0x04, 0x75, 0x04, 0xFF, 0x06, 0x6E, 0x04,
    0xCD, 0x1C, 0xB0, 0x20, 0xE6, 0x20, 0x1F, 0x58, 0xCF,
};
static const uint8_t int9_code[] = {
    0x50, 0xE4, 0x60, 0xCD, 0xF0, 0xE4, 0x61, 0x0C, 0x80, 0xE6, 0x61, 0x24, 0x7F, 0xE6, 0x61,
    0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF,
};

static int load_exe(dos *s, const char **error) {
    char path[1024];
    uint32_t scratch = 0x500;
    for (int i = 0; s->exe[i]; i++) w8(s, scratch + (uint32_t)i, (uint8_t)s->exe[i]);
    w8(s, scratch + (uint32_t)strlen(s->exe), 0);
    if (!host_path(s, scratch, path, sizeof path, 0, NULL)) { *error = "The game's program file is missing"; return 0; }
    FILE *f = fopen(path, "rb");
    if (!f) { *error = "Could not open the game's program file"; return 0; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *img = (uint8_t *)malloc((size_t)size);
    if (!img || fread(img, 1, (size_t)size, f) != (size_t)size) { fclose(f); free(img); *error = "Could not read the program"; return 0; }
    fclose(f);
    uint16_t psp = PSP_SEG, load = (uint16_t)(PSP_SEG + 0x10);
    if (size > 28 && img[0] == 'M' && img[1] == 'Z') {
        uint16_t *h = (uint16_t *)img;
        long total = (long)(h[2] - (h[1] ? 1 : 0)) * 512 + h[1];
        long hdr = (long)h[4] * 16;
        if (total > size) total = size;
        long body = total - hdr;
        if (body <= 0 || (uint32_t)load * 16 + (uint32_t)body > MEM_TOP * 16u) { free(img); *error = "Program too big"; return 0; }
        memcpy(s->mem + (uint32_t)load * 16, img + hdr, (size_t)body);
        s->code_lo = (uint32_t)load * 16;
        s->code_hi = s->code_lo + (uint32_t)body;
        for (int i = 0; i < h[3]; i++) {
            uint16_t off = (uint16_t)(img[h[12] + i * 4] | img[h[12] + i * 4 + 1] << 8);
            uint16_t seg = (uint16_t)(img[h[12] + i * 4 + 2] | img[h[12] + i * 4 + 3] << 8);
            uint32_t a = lin((uint16_t)(load + seg), off);
            w16(s, a, (uint16_t)(m16(s, a) + load));
        }
        s->cpu.sreg[SS] = (uint16_t)(load + h[7]);
        s->cpu.r[SP] = h[8];
        s->cpu.sreg[CS] = (uint16_t)(load + h[11]);
        s->cpu.ip = h[10];
    } else {
        memcpy(s->mem + (uint32_t)psp * 16 + 0x100, img, (size_t)(size > 0xFF00 ? 0xFF00 : size));
        s->code_lo = (uint32_t)psp * 16 + 0x100;
        s->code_hi = s->code_lo + (uint32_t)(size > 0xFF00 ? 0xFF00 : size);
        s->cpu.sreg[SS] = psp;
        s->cpu.r[SP] = 0xFFFE;
        s->cpu.sreg[CS] = psp;
        s->cpu.ip = 0x100;
    }
    free(img);
    s->cpu.sreg[DS] = s->cpu.sreg[ES] = psp;
    // PSP
    uint32_t p = (uint32_t)psp * 16;
    w8(s, p, 0xCD); w8(s, p + 1, 0x20);
    w16(s, p + 2, MEM_TOP);
    w16(s, p + 0x2C, ENV_SEG);
    w8(s, p + 0x50, 0xCD); w8(s, p + 0x51, 0x21); w8(s, p + 0x52, 0xCB);
    w8(s, p + 0x80, 0); w8(s, p + 0x81, 0x0D);
    for (int i = 0; i < 20; i++) w8(s, p + 0x18 + (uint32_t)i, i < 5 ? (uint8_t)i : 0xFF);
    w16(s, p + 0x32, 20);
    w16(s, p + 0x34, 0x18);
    w16(s, p + 0x36, psp);
    // environment
    const char env[] = "COMSPEC=C:\\COMMAND.COM\0PATH=C:\\\0\0\1\0";
    uint32_t e = (uint32_t)ENV_SEG * 16;
    memcpy(s->mem + e, env, sizeof env - 1);
    char prog[80];
    snprintf(prog, sizeof prog, "C:\\%s", s->exe);
    memcpy(s->mem + e + sizeof env - 1, prog, strlen(prog) + 1);
    s->psp = psp;
    s->dta = p + 0x80;
    s->blocks[0].seg = psp;
    s->blocks[0].size = (uint16_t)(MEM_TOP - psp);
    s->blocks[0].owner = psp;
    s->nblocks = 1;
    return 1;
}

dos *dos_create(const char *root, const char *exe, const char **error) {
    dos *s = (dos *)calloc(1, sizeof *s);
    if (!s) { *error = "Out of memory"; return NULL; }
    s->mem = (uint8_t *)calloc(1 << 20, 1);
    s->missed_cap = 1 << 16;
    s->missed = (uint32_t *)calloc((size_t)s->missed_cap, sizeof(uint32_t));
    if (!s->mem || !s->missed) { free(s->mem); free(s->missed); free(s); *error = "Out of memory"; return NULL; }
    snprintf(s->root, sizeof s->root, "%s", root);
    // Subfolders that look like disks (hold an INDEX file or are the only
    // other files): the game can be told one is in the drive.
    DIR *d = opendir(root);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) && s->ndisks < 8) {
            if (e->d_name[0] == '.') continue;
            char sub[1024], tmp[256];
            snprintf(sub, sizeof sub, "%s/%s", root, e->d_name);
            struct stat st;
            if (stat(sub, &st) || !S_ISDIR(st.st_mode)) continue;
            if (!match_entry(sub, "INDEX", tmp, sizeof tmp)) continue;
            snprintf(s->disks[s->ndisks++], sizeof s->disks[0], "%s", e->d_name);
        }
        closedir(d);
        // stable order
        for (int i = 0; i < s->ndisks; i++)
            for (int j = i + 1; j < s->ndisks; j++)
                if (strcasecmp(s->disks[i], s->disks[j]) > 0) {
                    char t[64];
                    memcpy(t, s->disks[i], sizeof t); memcpy(s->disks[i], s->disks[j], sizeof t); memcpy(s->disks[j], t, sizeof t);
                }
    }
    snprintf(s->exe, sizeof s->exe, "%s", exe);
    s->speed = 1;
    default_keymap(s);
    s->joy_fire = DOS_SELECT;
    x86 *z = &s->cpu;
    z->mem = s->mem;
    z->userdata = s;
    z->port_in = port_in;
    z->port_out = port_out;
    z->irq_ack = irq_ack;
    z->vga_rd = vga_rd;
    z->vga_wr = vga_wr;
    pg_vga_reset(&s->vga);
    z->flags = 0xF202;
    // IVT: every vector to its host trap; hardware ones to small handlers
    for (int n = 0; n < 256; n++) {
        w16(s, (uint32_t)n * 4, (uint16_t)(0x1000 + n * 4));
        w16(s, (uint32_t)n * 4 + 2, 0xF000);
        w8(s, TRAP_BASE + (uint32_t)n * 4, 0xCF);
    }
    memcpy(s->mem + 0xF0800, int8_code, sizeof int8_code);
    memcpy(s->mem + 0xF0840, int9_code, sizeof int9_code);
    w16(s, 8 * 4, 0x0800);
    w16(s, 9 * 4, 0x0840);
    w8(s, 0xF0900, 0xCF);
    w16(s, 0x1C * 4, 0x0900);
    // BIOS data area
    w16(s, 0x410, 0x0021);
    w16(s, 0x413, 640);
    w16(s, 0x41A, 0x1E);
    w16(s, 0x41C, 0x1E);
    w16(s, 0x463, 0x3D4);
    w8(s, 0xFFFFE, 0xFF);   // model byte: PC
    w8(s, 0xFC000, 0x21);   // Tandy 1000 signature
    s->imr = 0xBC;          // timer, keyboard, (and slave/others) per BIOS default
    s->imr = (uint8_t)~0x03;
    s->pit_reload[0] = 0;
    s->pit_access[0] = s->pit_access[2] = 3;
    s->pit_mode[0] = 3;
    s->next_irq0 = 65536UL * PIT_DIV;
    pg_sn76489_init(&s->psg);
    s->opl = pg_opl2_create();
    if (s->opl) pg_opl2_reset(s->opl);
    for (int i = 0; i < 4; i++) pg_sn76489_write(&s->psg, (uint8_t)(0x9F | i << 5));  // silence
    set_mode(s, 3);
    s->log[0] = 0;
    if (!load_exe(s, error)) { dos_destroy(s); return NULL; }
    return s;
}

void dos_destroy(dos *s) {
    if (!s) return;
    pg_native_free(&s->native);
    if (s->opl) pg_opl2_destroy(s->opl);
    for (int i = 0; i < DOS_MAX_FILES; i++) if (s->files[i]) fclose(s->files[i]);
    free(s->mem);
    free(s->missed);
    free(s->codemap);
    free(s->dirtymap);
    free(s->hints);
    free(s);
}

// Default keys (MicroLeague Wrestling): see dos.h.
static const uint32_t default_keys[] = {
    DOS_UP | 0x48u << 16 | 0x10u << 24, DOS_DOWN | 0x50u << 16 | 0x2Cu << 24, DOS_LEFT | 0x4Bu << 16, DOS_RIGHT | 0x4Du << 16,
    DOS_SELECT | 0x1Cu << 16 | 0x0Fu << 24, DOS_ESC | 0x01u << 16, DOS_F1 | 0x3Bu << 16, DOS_F2 | 0x3Cu << 16,
    DOS_F3 | 0x3Du << 16, DOS_F4 | 0x3Eu << 16, DOS_F5 | 0x3Fu << 16, DOS_DISK | 0x3Bu << 16,
    DOS_KEY1 | 0x02u << 16, DOS_KEY2 | 0x03u << 16,
};

static void default_keymap(dos *s) { dos_set_keymap(s, default_keys, (int)(sizeof default_keys / sizeof default_keys[0])); }

void dos_set_keymap(dos *s, const uint32_t *keys, int n) {
    if (n > (int)(sizeof s->keymap / sizeof s->keymap[0])) n = (int)(sizeof s->keymap / sizeof s->keymap[0]);
    memcpy(s->keymap, keys, sizeof(uint32_t) * (size_t)n);
    s->nkeymap = n;
}

void dos_set_joystick(dos *s, int on) { s->no_joystick = !on; }

void dos_set_inputs(dos *s, uint32_t bits) {
    uint32_t changed = bits ^ s->prev_inputs;
    if ((changed & bits & DOS_DISK) && s->ndisks) {
        dos_next_disk(s);
        logf_(s, "disk %s\n", s->disks[s->disk]);
    }
    for (int i = 0; i < s->nkeymap; i++) {
        uint32_t bit = s->keymap[i] & 0xFFFF;
        if (!(changed & bit)) continue;
        for (int k = 0; k < 2; k++) {
            uint8_t sc = (uint8_t)(s->keymap[i] >> (16 + 8 * k));
            if (sc) dos_key(s, (bits & bit) ? sc : (uint8_t)(sc | 0x80));
        }
    }
    s->prev_inputs = bits;
}

static void recompile_now(dos *s);

int dos_run_frame(dos *s, uint32_t *pixels, int16_t *audio) {
    x86 *z = &s->cpu;
    s->sample_count = 0;
    s->frame_start = s->frames * (unsigned long)FRAME_CYCLES;
    unsigned long end = s->frame_start + FRAME_CYCLES;
    while (z->cyc < end && !s->exited) {
        while (s->next_irq0 <= z->cyc) {
            s->irr |= 1;
            s->next_irq0 += (unsigned long)pit_period(s, 0) * PIT_DIV;
        }
        kbd_feed(s);
        z->intr = (uint8_t)pic_pending(s);
        unsigned long until = end < s->next_irq0 ? end : s->next_irq0;
        // A request waiting on IF or an in-service IRQ: look again soon.
        if (z->intr || s->irr) { unsigned long soon = z->cyc + 200; if (soon < until) until = soon; }
        if (s->keyq_head != s->keyq_tail) { unsigned long soon = z->cyc + 2000; if (soon < until) until = soon; }
        if (until <= z->cyc) until = z->cyc + 1;
        run_cpu(s, until);
    }
    if (s->exited && z->cyc < end) z->cyc = end;
    sound_catch_up(s);
    s->frames++;
    // Dynamic code: once new code has run on the interpreter (unpacked,
    // decrypted or loaded since the last compile), translate it too.
    if (s->dyn && s->native_wanted && s->frames >= s->next_compile && !s->exited &&
        (s->missed_count > s->compiled_missed + 64 || !s->native_ok ||
         (s->cpu.dirty_count && s->interp_steps > s->compiled_steps + 200000))) {
        recompile_now(s);
        s->next_compile = s->frames + 120;
    }
    render(s);
    memcpy(pixels, s->frame, sizeof s->frame);
    memcpy(audio, s->samples, sizeof(int16_t) * (size_t)s->sample_count);
    return s->sample_count;
}

void dos_set_dynamic_code(dos *s, int on) {
    s->dyn = on ? 1 : 0;
    if (s->dyn && s->missed_cap < (1 << 18)) {
        uint32_t *m = (uint32_t *)calloc(1 << 18, sizeof(uint32_t));
        if (m) { free(s->missed); s->missed = m; s->missed_cap = 1 << 18; s->missed_count = 0; }
    }
}

void dos_set_cpu(dos *s, int model) {
    s->cpu.model = (uint8_t)(model ? 1 : 0);
    load_flags(&s->cpu, s->cpu.flags);
}

void dos_set_speed(dos *s, int speed) {
    if (speed < 1) speed = 1;
    s->speed = speed;
    s->next_irq0 = s->cpu.cyc + (unsigned long)pit_period(s, 0) * PIT_DIV;
}

int dos_disk_count(dos *s) { return s->ndisks; }
const char *dos_disk_name(dos *s) { return s->ndisks ? s->disks[s->disk] : ""; }
void dos_next_disk(dos *s) { if (s->ndisks) s->disk = (s->disk + 1) % s->ndisks; }

int dos_take_missed(dos *s, uint32_t *out, int max) {
    int c = 0;
    for (int i = 0; i < s->missed_cap && c < max; i++) if (s->missed[i]) out[c++] = s->missed[i] - 1;
    return c;
}

static int fetch_code(void *user, uint32_t a) {
    dos *s = (dos *)user;
    // Without dynamic code only the program image as loaded: code the game
    // loads or builds later (drivers, overlays) stays with the interpreter.
    if (!code_ok(s, a)) return -1;
    if (s->codemap) s->codemap[a >> 3] |= (uint8_t)(1 << (a & 7));
    return s->mem[a];
}

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static int recompile(dos *s, const uint32_t *extra, int extra_count);

int dos_recompile(dos *s, const uint32_t *extra, int extra_count) {
    s->native_wanted = 1;
    if (s->dyn && extra != s->hints) {
        free(s->hints);
        s->hints = extra_count > 0 ? (uint32_t *)malloc(sizeof(uint32_t) * (size_t)extra_count) : NULL;
        s->nhints = s->hints ? extra_count : 0;
        if (s->hints) memcpy(s->hints, extra, sizeof(uint32_t) * (size_t)extra_count);
    }
    // Dynamic code: the hints wait until their code is in memory and has run.
    if (s->dyn) return recompile(s, NULL, 0);
    return recompile(s, extra, extra_count);
}

// With dynamic code: recompiles from memory as it is now, with the hints and
// everything the interpreter has run so far.
static void recompile_now(dos *s) {
    int n = s->nhints + s->missed_count;
    uint32_t *e = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(n + 1));
    if (!e) return;
    int c = 0;
    for (int i = 0; i < s->nhints; i++) {
        uint32_t a = lin((uint16_t)(s->hints[i] >> 16), (uint16_t)s->hints[i]);
        if (s->ran_pages[a >> 11] >> ((a >> 8) & 7) & 1) e[c++] = s->hints[i];  // its 256 bytes have run code
    }
    for (int i = 0; i < s->missed_cap; i++) if (s->missed[i]) e[c++] = s->missed[i] - 1;
    recompile(s, e, c);
    free(e);
    s->compiled_missed = s->missed_count;
    s->compiled_steps = s->interp_steps;
}

static int recompile(dos *s, const uint32_t *extra, int extra_count) {
    pg_native_free(&s->native);
    s->native_ok = 0;
    if (s->dyn) {
        if (!s->codemap) s->codemap = (uint8_t *)calloc((1 << 17) + 8, 1);
        else memset(s->codemap, 0, 1 << 17);
        if (!s->dirtymap) s->dirtymap = (uint8_t *)calloc((1 << 17) + 8, 1);
        else memset(s->dirtymap, 0, 1 << 17);
        s->cpu.codemap = NULL;
        s->cpu.dirtymap = s->dirtymap;
        s->code_changes += (int)(s->cpu.dirty_count != 0);
        s->cpu.dirty_count = 0;
        if (!s->codemap || !s->dirtymap) return 0;
    }
    int count = 1 + (extra_count > 0 ? extra_count : 0);
    uint32_t *entries = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)count);
    if (!entries) { snprintf(s->status_text, sizeof s->status_text, "Out of memory"); return 0; }
    entries[0] = (uint32_t)s->cpu.sreg[CS] << 16 | s->cpu.ip;
    for (int i = 0; i < extra_count; i++) entries[1 + i] = extra[i];
    pg_x86_config cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.fetch = fetch_code;
    cfg.user = s;
    cfg.entries = entries;
    cfg.entry_count = count;
    // Stop on the exact instruction where a slice's budget runs out, as the
    // interpreter does.
    cfg.check_every_instruction = 1;
    cfg.model = s->cpu.model;
    cfg.guard = s->dyn;
    double t0 = now_ms();
    pg_recomp_result res;
    int rc = pg_x86_recompile(&cfg, &res);
    free(entries);
    if (rc) { snprintf(s->status_text, sizeof s->status_text, "Recompiler failed; using the interpreter"); return 0; }
    double t1 = now_ms();
    pg_native_hooks hooks = {(void *)hook_fallback, (void *)hook_bank, (void *)hook_irq};
    rc = pg_native_build(&s->native, pg_x86rt_text, pg_x86_prelude, res.source, &hooks);
    double t2 = now_ms();
    s->translated = res.instructions;
    free(res.source);
    if (rc) {
        snprintf(s->status_text, sizeof s->status_text, "Native build failed, using the interpreter: %s", s->native.error);
        return 0;
    }
    s->native_ok = 1;
    if (s->dyn) s->cpu.codemap = s->codemap;
    s->compiles++;
    snprintf(s->status_text, sizeof s->status_text, "Recompiled %d instructions (%.0f ms) and compiled them (%.0f ms)",
             res.instructions, t1 - t0, t2 - t1);
    return 1;
}
