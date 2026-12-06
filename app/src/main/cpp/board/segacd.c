// Mega-CD board. See segacd.h.
#define _POSIX_C_SOURCE 200809L
#include "segacd.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "../m68k/m68k.h"
#include "../recomp/m68krecomp.h"

extern const char pg_m68krt_text[];
typedef void (*m68k_run_fn)(m68k *z, unsigned long until);

#define SUB_HZ 12500000.0
#define MAIN_HZ (53693175.0 / 7)
#define SECTOR_CYCLES (SUB_HZ / 75)
#define PCM_RATE (12500000.0 / 384)
#define OUT_RATE 48000.0

// sub BIOS layout (PRG-RAM): the documented jump table, and our own bits
#define SLOT(n) (0x5F0A + 6 * (n))   // _SETJMPTBL, _WAITVSYNC, _BURAM, _CDBOOT, _CDBIOS, _USERCALL0..3, ...
#define J_WAITVSYNC 0x5F10
#define J_BURAM 0x5F16
#define J_CDBOOT 0x5F1C
#define J_CDBIOS 0x5F22
#define J_USER0 0x5F28
#define J_USER1 0x5F2E
#define J_USER2 0x5F34
#define J_USER3 0x5F3A
#define J_LEVEL1 0x5F76
#define J_LEVEL2 0x5F7C
#define J_LEVEL3 0x5F82
#define J_LEVEL4 0x5F88
#define J_TRAP0 0x5F8E
#define HOST_BASE 0x5000             // host services: HOST_BASE + 2 * n, never run as code
#define HOST_END 0x5040
#define H_CDBIOS 0
#define H_BURAM 1
#define H_WAITVSYNC 2
#define H_SETJMPTBL 3
#define H_CDBOOT 4
#define STUB_RTE 0x5100
#define STUB_LEVEL2 0x5110
#define STUB_BOOT 0x5140
#define SUB_STACK 0x5E80
#define BIOS_STATUS 0x5E80           // CDBSTAT's table

static void logf_(segacd *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void logf_(segacd *s, const char *fmt, ...) {
    size_t n = strlen(s->log);
    if (n > sizeof s->log - 200) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s->log + n, sizeof s->log - n, fmt, ap);
    va_end(ap);
}

static void update_sub_irq(segacd *s);

// Code watching: a write to bytes that recompiled code came from sends that
// code back to the interpreter.
static inline void mark(m68k *z, const uint8_t *code, uint32_t a) {
    if (z->codemap_on && (code[a >> 3] >> (a & 7) & 1)) {
        z->dirtymap[a >> 3] |= (uint8_t)(1 << (a & 7));
        z->dirty_count++;
    }
}
static inline void mark_prg(segacd *s, uint32_t o) { mark(&s->sub, s->sub_code, o & 0x7FFFF); }
static inline void mark_wram(segacd *s, uint32_t o) {
    o &= 0x3FFFF;
    mark(&s->sub, s->sub_code, 0x80000 + o);
    mark(&s->md->cpu, s->main_code, 0x200000 + o);
}

// ---------------------------------------------------------------------------
// The disc

static int bcd(int v) { return (v / 10) << 4 | (v % 10); }

static int parse_msf(const char *p) {
    int m = 0, sec = 0, f = 0;
    if (sscanf(p, "%d:%d:%d", &m, &sec, &f) != 3) return -1;
    return (m * 60 + sec) * 75 + f;
}

static int load_cue(segacd *s, const char *cue, const char **error) {
    FILE *c = fopen(cue, "r");
    if (!c) { *error = "Could not open the .cue file"; return 0; }
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", cue);
    char *slash = strrchr(dir, '/');
    if (slash) slash[1] = 0; else dir[0] = 0;
    char line[1200];
    FILE *cur = NULL;
    long cur_size = 0;
    uint32_t file_lba = 0;  // absolute LBA of the current file's first sector
    int t = -1;
    while (fgets(line, sizeof line, c)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (!strncmp(p, "FILE", 4)) {
            char *q1 = strchr(p, '"'), *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
            if (!q1 || !q2) continue;
            if (cur) file_lba += (uint32_t)(cur_size / 2352);
            char path[2300];
            snprintf(path, sizeof path, "%s%.*s", dir, (int)(q2 - q1 - 1), q1 + 1);
            cur = fopen(path, "rb");
            if (!cur) { fclose(c); *error = "A .bin file named in the .cue is missing"; return 0; }
            fseek(cur, 0, SEEK_END);
            cur_size = ftell(cur);
        } else if (!strncmp(p, "TRACK", 5)) {
            if (t + 1 >= SCD_MAX_TRACKS || !cur) break;
            t++;
            s->track[t].file = cur;
            s->track[t].audio = strstr(p, "AUDIO") != NULL;
            s->track[t].sector_size = strstr(p, "/2048") ? 2048 : 2352;
            s->track[t].lba = file_lba;
            s->track[t].file_offset = 0;
        } else if (!strncmp(p, "INDEX 01", 8) && t >= 0) {
            int f = parse_msf(p + 9);
            if (f < 0) f = 0;
            s->track[t].lba = file_lba + (uint32_t)f;
            s->track[t].file_offset = (long)f * s->track[t].sector_size;
        }
    }
    fclose(c);
    if (cur) file_lba += (uint32_t)(cur_size / 2352);
    s->tracks = t + 1;
    if (s->tracks < 1 || s->track[0].audio) { *error = "The .cue has no data track"; return 0; }
    for (int i = 0; i < s->tracks; i++) {
        uint32_t end = i + 1 < s->tracks && s->track[i + 1].file == s->track[i].file ? s->track[i + 1].lba : 0;
        if (!end) {
            fseek(s->track[i].file, 0, SEEK_END);
            long size = ftell(s->track[i].file);
            end = s->track[i].lba + (uint32_t)((size - s->track[i].file_offset) / s->track[i].sector_size);
        }
        s->track[i].sectors = end - s->track[i].lba;
    }
    s->disc_sectors = s->track[s->tracks - 1].lba + s->track[s->tracks - 1].sectors;
    return 1;
}

static int track_of(segacd *s, uint32_t lba) {
    for (int i = s->tracks - 1; i >= 0; i--) if (lba >= s->track[i].lba) return i;
    return 0;
}

// Reads a data sector: 2048 bytes to out; returns its header (MSF + mode).
static uint32_t read_data(segacd *s, uint32_t lba, uint8_t *out) {
    scd_track *t = &s->track[0];
    memset(out, 0, 2048);
    uint32_t a = lba + 150;
    uint32_t hdr = (uint32_t)bcd((int)(a / 4500)) << 24 | (uint32_t)bcd((int)(a / 75 % 60)) << 16 | (uint32_t)bcd((int)(a % 75)) << 8 | 1;
    if (lba >= t->sectors) return hdr;
    long off = t->file_offset + (long)(lba - t->lba) * t->sector_size + (t->sector_size == 2352 ? 16 : 0);
    if (fseek(t->file, off, SEEK_SET) == 0 && fread(out, 1, 2048, t->file) != 2048) {}
    return hdr;
}

static int read_audio(segacd *s, uint32_t lba, int16_t *out) {
    int i = track_of(s, lba);
    scd_track *t = &s->track[i];
    memset(out, 0, 2352);
    if (!t->audio || lba >= t->lba + t->sectors) return 0;
    long off = t->file_offset + (long)(lba - t->lba) * 2352;
    uint8_t raw[2352];
    if (fseek(t->file, off, SEEK_SET) || fread(raw, 1, 2352, t->file) != 2352) return 0;
    for (int k = 0; k < 1176; k++) out[k] = (int16_t)(raw[k * 2] | raw[k * 2 + 1] << 8);
    return 1;
}

// ---------------------------------------------------------------------------
// The drive: sectors arrive in the CDC's buffer while reading

static void drive_catch_up(segacd *s) {
    while (s->reading && s->sub.cyc >= s->next_sector) {
        s->next_sector += (unsigned long)SECTOR_CYCLES;
        if (s->read_end && s->read_lba >= s->read_end) { s->reading = 0; break; }
        if (s->buf_count == 8) { memmove(s->buf_lba, s->buf_lba + 1, sizeof(uint32_t) * 7); s->buf_count--; }  // overrun: the oldest goes
        s->buf_lba[s->buf_count++] = s->read_lba++;
    }
}

static void start_read(segacd *s, uint32_t lba, uint32_t count) {
    s->reading = 1;
    s->read_lba = lba;
    s->read_end = count ? lba + count : 0;
    s->buf_count = 0;
    s->xfer_ready = 0;
    s->next_sector = s->sub.cyc + (unsigned long)(SECTOR_CYCLES * 4);  // a short seek
}

// The CDC hands the sector it took from the buffer to its destination.
static void sub_write8(segacd *s, uint32_t a, uint8_t v);
static void cdc_transfer_dma(segacd *s) {
    int dd = (s->cdc_mode >> 8) & 7;
    uint32_t addr = (uint32_t)s->dma_addr;
    switch (dd) {
    case 4:  // PCM wave RAM
        for (int i = 0; i < 2048; i++) s->pcm_ram[(addr * 2 + (uint32_t)i) & 0xFFFF] = s->xfer[i];
        break;
    case 5:  // PRG-RAM
        for (int i = 0; i < 2048; i++) { uint32_t o = (addr * 8 + (uint32_t)i) & 0x7FFFF; s->prg[o] = s->xfer[i]; mark_prg(s, o); }
        break;
    case 7:  // word RAM
        if (s->mode_1m) {
            uint32_t bank = s->ret ? 0 : 0x20000;  // the sub CPU's half
            for (int i = 0; i < 2048; i++) { uint32_t o = bank + ((addr * 8 + (uint32_t)i) & 0x1FFFF); s->wram[o] = s->xfer[i]; mark_wram(s, o); }
        } else {
            for (int i = 0; i < 2048; i++) { uint32_t o = (addr * 8 + (uint32_t)i) & 0x3FFFF; s->wram[o] = s->xfer[i]; mark_wram(s, o); }
        }
        break;
    default:
        return;
    }
    s->xfer_words = 0;
    s->cdc_mode = (uint16_t)((s->cdc_mode | 0x8000) & ~0x4000);  // EDT
}

static uint16_t host_data(segacd *s) {
    if (!s->xfer_words) return 0;
    uint16_t v = (uint16_t)(s->xfer[s->xfer_pos] << 8 | s->xfer[s->xfer_pos + 1]);
    s->xfer_pos += 2;
    if (--s->xfer_words == 0) s->cdc_mode = (uint16_t)((s->cdc_mode | 0x8000) & ~0x4000);
    return v;
}

// ---------------------------------------------------------------------------
// Sub CPU memory

static uint8_t pcm_read(segacd *s, uint32_t a) {
    uint32_t off = (a & 0x7FFF) >> 1;
    if (off >= 0x1000) return s->pcm_ram[(uint32_t)s->pcm_bank << 12 | (off & 0xFFF)];
    if (off >= 0x10 && off < 0x20) {  // channel address counters
        scd_pcm_channel *c = &s->pcm[(off - 0x10) >> 1];
        uint32_t addr = c->addr >> 11;
        return (off & 1) ? (uint8_t)(addr >> 8) : (uint8_t)addr;
    }
    return 0;
}

static void pcm_write(segacd *s, uint32_t a, uint8_t v) {
    uint32_t off = (a & 0x7FFF) >> 1;
    if (off >= 0x1000) { s->pcm_ram[(uint32_t)s->pcm_bank << 12 | (off & 0xFFF)] = v; return; }
    scd_pcm_channel *c = &s->pcm[s->pcm_sel];
    switch (off & 0xF) {
    case 0: c->env = v; break;
    case 1: c->pan = v; break;
    case 2: c->fd = (uint16_t)((c->fd & 0xFF00) | v); break;
    case 3: c->fd = (uint16_t)((c->fd & 0x00FF) | v << 8); break;
    case 4: c->ls_lo = v; break;
    case 5: c->ls_hi = v; break;
    case 6: c->st = v; break;
    case 7:
        s->pcm_enable = (v >> 7) & 1;
        if (v & 0x40) s->pcm_sel = v & 7; else s->pcm_bank = v & 15;
        break;
    case 8:
        for (int i = 0; i < 8; i++) {
            int on = !((v >> i) & 1);
            if (on && !s->pcm[i].on) s->pcm[i].addr = (uint32_t)s->pcm[i].st << 19;
            s->pcm[i].on = on;
        }
        s->pcm_on_mask = v;
        break;
    }
}

static uint8_t *sub_wram(segacd *s, uint32_t a) {
    if (!s->mode_1m) return (a >= 0x080000 && a < 0x0C0000) ? &s->wram[a & 0x3FFFF] : NULL;
    // 1M: the sub CPU's bank at 0C0000 (the dot-image view at 080000 is not done)
    uint32_t bank = s->ret ? 0 : 0x20000;
    if (a >= 0x0C0000 && a < 0x0E0000) return &s->wram[bank + (a & 0x1FFFF)];
    return NULL;
}

static uint16_t ga_sub_read(segacd *s, uint32_t r) {
    switch (r & 0x1FE) {
    case 0x00: return (uint16_t)(s->led << 8 | 1);
    case 0x02: return (uint16_t)(s->main_wp << 8 | (s->mode_1m ? 4 : 0) | (s->dmna ? 2 : 0) | (s->ret ? 1 : 0));
    case 0x04: return s->cdc_mode;
    case 0x06: return 0;
    case 0x08: return host_data(s);
    case 0x0A: return s->dma_addr;
    case 0x0C: return s->stopwatch;
    case 0x0E: return (uint16_t)(s->comm_main << 8 | s->comm_sub);
    case 0x30: return s->timer;
    case 0x32: return s->int_mask;
    case 0x34: return (uint16_t)s->fader;
    case 0x58: return (uint16_t)((s->gfx_end && s->sub.cyc < s->gfx_end ? 0x8000 : 0) | (s->stamp_size & 7));
    case 0x5A: return s->stamp_map;
    case 0x5C: return s->buf_vcells;
    case 0x5E: return s->buf_start;
    case 0x60: return s->buf_offset;
    case 0x62: return s->buf_hdots;
    case 0x64: return s->buf_vdots;
    }
    if (r >= 0x10 && r < 0x20) return s->comm_cmd[(r - 0x10) >> 1];
    if (r >= 0x20 && r < 0x30) return s->comm_stat[(r - 0x20) >> 1];
    return 0;
}

static void gfx_run(segacd *s, uint16_t trace);

static void set_mode_sub(segacd *s, uint8_t v) {
    int mode = (v >> 2) & 1;
    if (mode != s->mode_1m) s->mode_1m = mode;
    s->pm = (v >> 3) & 3;
    if (!s->mode_1m) {
        if (v & 1) { s->ret = 1; s->dmna = 0; }  // word RAM back to the main CPU
    } else {
        s->ret = v & 1;  // 1M: which bank the main CPU has
        s->dmna = 0;
    }
}

static void ga_sub_write(segacd *s, uint32_t r, int size, uint16_t v) {
    r &= 0x1FF;
    // byte writes land on their own half
    if (size == 1) {
        uint16_t cur = ga_sub_read(s, r & ~1u);
        v = (r & 1) ? (uint16_t)((cur & 0xFF00) | (v & 0xFF)) : (uint16_t)((cur & 0x00FF) | (v & 0xFF) << 8);
        if ((r & ~1u) == 0x02) { if (r & 1) set_mode_sub(s, (uint8_t)v); return; }
        if ((r & ~1u) == 0x0E) { if (r & 1) s->comm_sub = (uint8_t)v; return; }
        r &= ~1u;
    }
    switch (r) {
    case 0x00: s->led = (uint8_t)(v >> 8); return;
    case 0x02: set_mode_sub(s, (uint8_t)v); return;
    case 0x04: s->cdc_mode = (uint16_t)((s->cdc_mode & 0xC000) | (v & 0x07FF)); return;
    case 0x06: return;
    case 0x0A: s->dma_addr = v; return;
    case 0x0C: s->stopwatch = 0; return;
    case 0x0E: s->comm_sub = (uint8_t)v; return;
    case 0x30:
        s->timer = (uint8_t)v;
        s->timer_next = s->sub.cyc + (unsigned long)(s->timer + 1) * 384;
        return;
    case 0x32: s->int_mask = (uint8_t)v; update_sub_irq(s); return;
    case 0x34: s->fader = v; return;
    case 0x58: s->stamp_size = v & 7; return;
    case 0x5A: s->stamp_map = v; return;
    case 0x5C: s->buf_vcells = v & 0x1F; return;
    case 0x5E: s->buf_start = v; return;
    case 0x60: s->buf_offset = v & 0x3F; return;
    case 0x62: s->buf_hdots = v & 0x1FF; return;
    case 0x64: s->buf_vdots = v & 0xFF; return;
    case 0x66: gfx_run(s, v); return;
    }
    if (r >= 0x20 && r < 0x30) s->comm_stat[(r - 0x20) >> 1] = v;
}

static uint8_t sub_read8(segacd *s, uint32_t a) {
    a &= 0xFFFFFF;
    if (a < 0x80000) return s->prg[a];
    uint8_t *w = sub_wram(s, a);
    if (w) return *w;
    if (a >= 0xFE0000 && a < 0xFF0000) return (a & 1) ? s->bram[(a >> 1) & 0x1FFF] : 0xFF;
    if (a >= 0xFF0000 && a < 0xFF8000) return (a & 1) ? pcm_read(s, a) : 0;
    if (a >= 0xFF8000) { uint16_t v = ga_sub_read(s, a & 0x1FE); return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8); }
    return 0;
}

static uint16_t sub_read16(segacd *s, uint32_t a) {
    a &= 0xFFFFFE;
    if (a < 0x80000) return (uint16_t)(s->prg[a] << 8 | s->prg[a + 1]);
    uint8_t *w = sub_wram(s, a);
    if (w) return (uint16_t)(w[0] << 8 | w[1]);
    if (a >= 0xFF8000) return ga_sub_read(s, a & 0x1FE);
    return (uint16_t)(sub_read8(s, a) << 8 | sub_read8(s, a + 1));
}

static void sub_write8(segacd *s, uint32_t a, uint8_t v) {
    a &= 0xFFFFFF;
    if (a < 0x80000) { s->prg[a] = v; mark_prg(s, a); return; }
    uint8_t *w = sub_wram(s, a);
    if (w) { *w = v; mark_wram(s, (uint32_t)(w - s->wram)); return; }
    if (a >= 0xFE0000 && a < 0xFF0000) { if (a & 1) s->bram[(a >> 1) & 0x1FFF] = v; return; }
    if (a >= 0xFF0000 && a < 0xFF8000) { if (a & 1) pcm_write(s, a, v); return; }
    if (a >= 0xFF8000) ga_sub_write(s, a, 1, v);
}

static void sub_write16(segacd *s, uint32_t a, uint16_t v) {
    a &= 0xFFFFFE;
    if (a < 0x80000) { s->prg[a] = (uint8_t)(v >> 8); s->prg[a + 1] = (uint8_t)v; mark_prg(s, a); mark_prg(s, a + 1); return; }
    uint8_t *w = sub_wram(s, a);
    if (w) {
        w[0] = (uint8_t)(v >> 8);
        w[1] = (uint8_t)v;
        mark_wram(s, (uint32_t)(w - s->wram));
        mark_wram(s, (uint32_t)(w - s->wram) + 1);
        return;
    }
    if (a >= 0xFF8000) { ga_sub_write(s, a, 2, v); return; }
    sub_write8(s, a + 1, (uint8_t)v);
}

static uint8_t c_read8(void *u, uint32_t a) { return sub_read8((segacd *)u, a); }
static uint16_t c_read16(void *u, uint32_t a) { return sub_read16((segacd *)u, a); }
static void c_write8(void *u, uint32_t a, uint8_t v) { sub_write8((segacd *)u, a, v); }
static void c_write16(void *u, uint32_t a, uint16_t v) { sub_write16((segacd *)u, a, v); }

static uint32_t srd32(segacd *s, uint32_t a) { return (uint32_t)sub_read16(s, a) << 16 | sub_read16(s, a + 2); }
static void swr32(segacd *s, uint32_t a, uint32_t v) { sub_write16(s, a, (uint16_t)(v >> 16)); sub_write16(s, a + 2, (uint16_t)v); }

// ---------------------------------------------------------------------------
// Graphics: each line of the image buffer follows a trace vector (start X, Y
// in 13.3 dots, steps in 5.11) across the stamp map; the dots land in the
// buffer as 4-bit cell pixels. Done at once; busy for a while, then level 1.

static int gfx_dot(segacd *s, uint32_t x, uint32_t y) {
    int big_map = (s->stamp_size >> 2) & 1, big_stamp = (s->stamp_size >> 1) & 1, repeat = s->stamp_size & 1;
    uint32_t mapdots = big_map ? 4096 : 256, sz = big_stamp ? 32 : 16;
    x >>= 11;
    y >>= 11;
    if (x >= mapdots || y >= mapdots) {
        if (!repeat) return 0;
        x &= mapdots - 1;
        y &= mapdots - 1;
    }
    uint32_t mapw = mapdots / sz;
    uint32_t base = ((uint32_t)s->stamp_map << 2) & 0x3FFFF;
    uint32_t e = base + ((y / sz) * mapw + x / sz) * 2;
    uint16_t entry = (uint16_t)(s->wram[e & 0x3FFFF] << 8 | s->wram[(e + 1) & 0x3FFFF]);
    uint32_t n = entry & 0x7FF;
    if (big_stamp) n &= ~3u;
    if (!n) return 0;
    uint32_t px = x % sz, py = y % sz, qx, qy;
    if (entry & 0x8000) px = sz - 1 - px;
    switch ((entry >> 13) & 3) {
    case 0: qx = px; qy = py; break;
    case 1: qx = py; qy = sz - 1 - px; break;
    case 2: qx = sz - 1 - px; qy = sz - 1 - py; break;
    default: qx = sz - 1 - py; qy = px; break;
    }
    uint32_t cells = sz / 8;
    uint32_t a = n * 0x80 + ((qx >> 3) * cells + (qy >> 3)) * 32 + (qy & 7) * 4 + ((qx & 7) >> 1);
    uint8_t b = s->wram[a & 0x3FFFF];
    return (qx & 1) ? b & 15 : b >> 4;
}

static void gfx_run(segacd *s, uint16_t trace) {
    uint32_t tv = ((uint32_t)trace << 2) & 0x3FFFF;
    uint32_t start = ((uint32_t)s->buf_start << 2) & 0x3FFE0;
    uint32_t vcells = (uint32_t)s->buf_vcells + 1;
    int xo = s->buf_offset & 7, yo = (s->buf_offset >> 3) & 7;
    int w = s->buf_hdots, h = s->buf_vdots;
    for (int l = 0; l < h; l++) {
        uint32_t t = tv + (uint32_t)l * 8;
#define W16(o) ((uint16_t)(s->wram[(t + (o)) & 0x3FFFF] << 8 | s->wram[(t + (o) + 1) & 0x3FFFF]))
        uint32_t x = (uint32_t)W16(0) << 8, y = (uint32_t)W16(2) << 8;
        int32_t dx = (int16_t)W16(4), dy = (int16_t)W16(6);
#undef W16
        uint32_t Y = (uint32_t)(yo + l);
        for (int p = 0; p < w; p++) {
            int dot = gfx_dot(s, x & 0xFFFFFF, y & 0xFFFFFF);
            x += (uint32_t)dx;
            y += (uint32_t)dy;
            uint32_t X = (uint32_t)(xo + p);
            uint32_t a = (start + ((X >> 3) * vcells + (Y >> 3)) * 32 + (Y & 7) * 4 + ((X & 7) >> 1)) & 0x3FFFF;
            uint8_t old = s->wram[a];
            int cur = (X & 1) ? old & 15 : old >> 4;
            if (s->pm == 1 && cur) continue;   // underwrite
            if (s->pm == 2 && !dot) continue;  // overwrite
            s->wram[a] = (X & 1) ? (uint8_t)((old & 0xF0) | dot) : (uint8_t)((old & 0x0F) | dot << 4);
            mark_wram(s, a);
        }
    }
    s->gfx_end = s->sub.cyc + (unsigned long)(w * h) * 3 + 200;
}

// ---------------------------------------------------------------------------
// Main CPU side (through md's expansion hooks)

static uint16_t ga_main_read(segacd *s, uint32_t r) {
    switch (r & 0x3E) {
    case 0x00: return (uint16_t)((s->ifl2 ? 0x0100 : 0) | (s->sub_busreq ? 2 : 0) | (s->sub_running ? 1 : 0));
    case 0x02: return (uint16_t)(s->main_wp << 8 | s->prg_bank << 6 | (s->mode_1m ? 4 : 0) | (s->dmna ? 2 : 0) | (s->ret ? 1 : 0));
    case 0x04: return s->cdc_mode & 0xC700;
    case 0x08: return ((s->cdc_mode >> 8) & 7) == 2 ? host_data(s) : 0;
    case 0x0C: return s->stopwatch;
    case 0x0E: return (uint16_t)(s->comm_main << 8 | s->comm_sub);
    }
    r &= 0x3E;
    if (r >= 0x10 && r < 0x20) return s->comm_cmd[(r - 0x10) >> 1];
    if (r >= 0x20 && r < 0x30) return s->comm_stat[(r - 0x20) >> 1];
    return 0;
}

static void main_mode_write(segacd *s, uint8_t v) {
    s->prg_bank = (v >> 6) & 3;
    if (v & 2) {
        if (!s->mode_1m) { s->dmna = 1; s->ret = 0; }  // 2M: word RAM to the sub CPU
        else s->dmna = 1;                              // 1M: asks for a bank swap
    }
}

static void ga_main_write(segacd *s, uint32_t r, int size, uint16_t v) {
    r &= 0x3F;
    if (size == 1) {
        switch (r) {
        case 0x00:  // IFL2
            if (v & 1) { s->ifl2 = 1; update_sub_irq(s); }
            return;
        case 0x01:
            s->sub_running = v & 1;
            s->sub_busreq = (v >> 1) & 1;
            return;
        case 0x02: s->main_wp = (uint8_t)v; return;
        case 0x03: main_mode_write(s, (uint8_t)v); return;
        case 0x0E: s->comm_main = (uint8_t)v; return;
        case 0x0F: return;
        }
        if (r >= 0x10 && r < 0x20) {
            uint16_t *c = &s->comm_cmd[(r - 0x10) >> 1];
            *c = (r & 1) ? (uint16_t)((*c & 0xFF00) | (v & 0xFF)) : (uint16_t)((*c & 0x00FF) | (v & 0xFF) << 8);
        }
        return;
    }
    switch (r) {
    case 0x00:
        if (v & 0x100) { s->ifl2 = 1; update_sub_irq(s); }
        s->sub_running = v & 1;
        s->sub_busreq = (v >> 1) & 1;
        return;
    case 0x02: s->main_wp = (uint8_t)(v >> 8); main_mode_write(s, (uint8_t)v); return;
    case 0x0E: s->comm_main = (uint8_t)(v >> 8); return;
    }
    if (r >= 0x10 && r < 0x20) s->comm_cmd[(r - 0x10) >> 1] = v;
}

static uint8_t *main_wram(segacd *s, uint32_t a) {
    if (a < 0x200000 || a >= 0x240000) return NULL;
    if (!s->mode_1m) return &s->wram[a & 0x3FFFF];
    if (a < 0x220000) return &s->wram[(s->ret ? 0x20000 : 0) + (a & 0x1FFFF)];  // the main CPU's bank
    return NULL;
}

static int ext_read(void *u, uint32_t a, int size, uint16_t *out) {
    segacd *s = (segacd *)u;
    if ((a & 0xFFFF00) == 0xA12000) {
        uint16_t v = ga_main_read(s, a & 0x3E);
        *out = size == 2 ? v : (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8);
        return 1;
    }
    if (a < 0x20000) {
        *out = size == 2 ? (uint16_t)(s->bios[a & 0x1FFFE] << 8 | s->bios[(a & 0x1FFFE) + 1]) : s->bios[a];
        return 1;
    }
    if (a < 0x40000) {
        uint32_t p = (uint32_t)s->prg_bank << 17 | (a & 0x1FFFF);
        *out = size == 2 ? (uint16_t)(s->prg[p & ~1u] << 8 | s->prg[(p & ~1u) + 1]) : s->prg[p];
        return 1;
    }
    uint8_t *w = main_wram(s, a & (size == 2 ? ~1u : ~0u));
    if (w) { *out = size == 2 ? (uint16_t)(w[0] << 8 | w[1]) : w[0]; return 1; }
    *out = size == 2 ? 0xFFFF : 0xFF;
    return 1;
}

static int ext_write(void *u, uint32_t a, int size, uint16_t v) {
    segacd *s = (segacd *)u;
    if ((a & 0xFFFF00) == 0xA12000) { ga_main_write(s, a, size, v); return 1; }
    if (a < 0x20000) return 1;
    if (a < 0x40000) {
        uint32_t p = (uint32_t)s->prg_bank << 17 | (a & 0x1FFFF);
        if (size == 2) { s->prg[p & ~1u] = (uint8_t)(v >> 8); s->prg[(p & ~1u) + 1] = (uint8_t)v; mark_prg(s, p & ~1u); mark_prg(s, (p & ~1u) + 1); }
        else { s->prg[p] = (uint8_t)v; mark_prg(s, p); }
        return 1;
    }
    uint8_t *w = main_wram(s, a & (size == 2 ? ~1u : ~0u));
    if (w) {
        uint32_t o = (uint32_t)(w - s->wram);
        if (size == 2) { w[0] = (uint8_t)(v >> 8); w[1] = (uint8_t)v; mark_wram(s, o); mark_wram(s, o + 1); }
        else { w[0] = (uint8_t)v; mark_wram(s, o); }
    }
    return 1;
}

// ---------------------------------------------------------------------------
// Sub CPU interrupts

static void update_sub_irq(segacd *s) {
    int lvl = 0;
    if (s->ifl2 && (s->int_mask & 0x04)) lvl = 2;
    if (s->timer_pending && (s->int_mask & 0x08)) lvl = 3;
    if (!lvl && s->gfx_pending && (s->int_mask & 0x02)) lvl = 1;
    s->sub.irq_level = lvl;
}

static void sub_take_interrupts(m68k *z) {
    segacd *s = (segacd *)z->userdata;
    int lvl = z->irq_level;
    if (lvl > 0 && (lvl == 7 || lvl > ((z->sr >> 8) & 7))) {
        m68k_take_interrupts(z);
        z->stopped = 0;
        if (lvl == 2) s->ifl2 = 0;
        else if (lvl == 3) s->timer_pending = 0;
        else if (lvl == 1) s->gfx_pending = 0;
        update_sub_irq(s);
    }
}

// ---------------------------------------------------------------------------
// The sub BIOS's services

static void set_carry(segacd *s, int c) {
    m68k *z = &s->sub;
    set_sr(z, (uint16_t)((z->sr & ~1u) | (c ? 1 : 0)));
}

static void cdbios(segacd *s) {
    m68k *z = &s->sub;
    int fn = (int)(z->d[0] & 0xFFFF);
    drive_catch_up(s);
    set_carry(s, 0);
    switch (fn) {
    case 0x02: s->cdda_playing = 0; break;                       // MSCSTOP
    case 0x03: s->cdda_playing = 0; break;                       // MSCPAUSEON
    case 0x04: if (s->cdda_track) s->cdda_playing = 1; break;    // MSCPAUSEOFF
    case 0x08: s->reading = 0; break;                            // ROMPAUSEON
    case 0x09: s->reading = 1; s->next_sector = z->cyc + (unsigned long)SECTOR_CYCLES; break;  // ROMPAUSEOFF
    case 0x0A: break;                                            // DRVOPEN
    case 0x10: break;                                            // DRVINIT
    case 0x11: case 0x12: case 0x13: {                           // MSCPLAY, MSCPLAY1, MSCPLAYR
        int t = sub_read16(s, z->a[0]) - 1;
        if (t >= 0 && t < s->tracks && s->track[t].audio) {
            s->cdda_track = t + 1;
            s->cdda_lba = s->track[t].lba;
            s->cdda_end = fn == 0x11 ? s->disc_sectors : s->track[t].lba + s->track[t].sectors;
            s->cdda_loop_lba = s->track[t].lba;
            s->cdda_repeat = fn == 0x13;
            s->cdda_playing = 1;
            s->cdda_have = 0;
        }
        logf_(s, "CD audio track %d (%02X)\n", t + 1, fn);
        break;
    }
    case 0x17: start_read(s, srd32(s, z->a[0]), 0); break;                          // ROMREAD
    case 0x18: s->reading = 0; s->read_lba = srd32(s, z->a[0]); break;              // ROMSEEK
    case 0x20: start_read(s, srd32(s, z->a[0]), srd32(s, z->a[0] + 4)); break;      // ROMREADN
    case 0x21: {                                                                    // ROMREADE
        uint32_t a = srd32(s, z->a[0]), b = srd32(s, z->a[0] + 4);
        start_read(s, a, b > a ? b - a : 1);
        break;
    }
    case 0x80: set_carry(s, 0); break;                           // CDBCHK: never busy
    case 0x81:                                                   // CDBSTAT
        sub_write16(s, BIOS_STATUS, (uint16_t)(s->cdda_playing ? 0x0100 : s->reading ? 0x0000 : 0x0000));
        z->a[0] = BIOS_STATUS;
        break;
    case 0x83: {                                                 // CDBTOCREAD
        int t = (int)(z->d[1] & 0xFF) - 1;
        if (t < 0 || t >= s->tracks) t = 0;
        uint32_t a = s->track[t].lba + 150;
        z->d[0] = (uint32_t)bcd((int)(a / 4500)) << 24 | (uint32_t)bcd((int)(a / 75 % 60)) << 16 | (uint32_t)bcd((int)(a % 75)) << 8;
        z->d[1] = (uint32_t)(t + 1) | (s->track[t].audio ? 0 : 0xFF00);
        break;
    }
    case 0x85: case 0x86: s->fader = (int)(z->d[1] & 0x7FFF); break;   // FDRSET, FDRCHG
    case 0x87: case 0x88:                                       // CDCSTART, CDCSTARTP
        if (!s->reading) { s->reading = 1; s->next_sector = z->cyc + (unsigned long)SECTOR_CYCLES; }
        break;
    case 0x89: s->reading = 0; s->buf_count = 0; break;          // CDCSTOP
    case 0x8A: set_carry(s, s->buf_count == 0); break;           // CDCSTAT: carry clear when a sector waits
    case 0x8B:                                                   // CDCREAD
        if (!s->buf_count) { set_carry(s, 1); break; }
        s->xfer_header = read_data(s, s->buf_lba[0], s->xfer);
        memmove(s->buf_lba, s->buf_lba + 1, sizeof(uint32_t) * 7);
        s->buf_count--;
        s->xfer_words = 1024;
        s->xfer_pos = 0;
        s->xfer_ready = 1;
        s->cdc_mode = (uint16_t)((s->cdc_mode & ~0x8000) | 0x4000);  // DSR
        z->d[0] = s->xfer_header;
        z->d[1] = 0;
        cdc_transfer_dma(s);
        break;
    case 0x8C: {                                                 // CDCTRN: to a0, header to a1
        if (!s->xfer_ready) { set_carry(s, 1); break; }
        for (int i = 0; i < 2048; i += 2) sub_write16(s, z->a[0] + (uint32_t)i, (uint16_t)(s->xfer[i] << 8 | s->xfer[i + 1]));
        swr32(s, z->a[1], s->xfer_header);
        z->a[0] += 2048;
        z->a[1] += 4;
        s->xfer_words = 0;
        s->cdc_mode = (uint16_t)((s->cdc_mode | 0x8000) & ~0x4000);
        break;
    }
    case 0x8D: s->xfer_ready = 0; break;                         // CDCACK
    case 0x8E: case 0x8F: case 0x90: break;                      // SCDINIT SCDSTART SCDSTOP
    case 0x91: case 0x92: case 0x93: case 0x94: set_carry(s, 1); break;  // subcode: none
    case 0x95: break;                                            // LEDSET
    case 0x96: break;                                            // CDCSETMODE
    default: logf_(s, "CDBIOS %02X\n", fn); break;
    }
}

static void buram(segacd *s) {
    m68k *z = &s->sub;
    int fn = (int)(z->d[0] & 0xFFFF);
    set_carry(s, 0);
    switch (fn) {
    case 0x00: z->d[0] = 0x100; z->d[1] = 0; break;     // BRMINIT: formatted, 256 blocks
    case 0x01: z->d[0] = 0xFD; z->d[1] = 0; break;      // BRMSTAT: free blocks, no files
    case 0x02: set_carry(s, 1); break;                  // BRMSERCH: not found
    case 0x03: set_carry(s, 1); break;                  // BRMREAD
    case 0x04: break;                                   // BRMWRITE (not kept yet)
    case 0x05: break;                                   // BRMDEL
    case 0x06: break;                                   // BRMFORMAT
    case 0x07: z->d[0] = 0; set_carry(s, 0); break;     // BRMDIR
    case 0x08: break;                                   // BRMVERIFY
    default: logf_(s, "BURAM %02X\n", fn); break;
    }
}

static void host_service(segacd *s) {
    m68k *z = &s->sub;
    int n = (int)((z->pc - HOST_BASE) >> 1);
    s->hle_calls++;
    switch (n) {
    case H_CDBIOS: cdbios(s); break;
    case H_BURAM: buram(s); break;
    case H_WAITVSYNC:
        if (!s->vsync_flag) { z->cyc += 64; return; }  // runs again until the next VBlank
        s->vsync_flag = 0;
        break;
    case H_SETJMPTBL: break;
    case H_CDBOOT: logf_(s, "CDBOOT %X\n", z->d[0]); break;
    }
    z->pc = srd32(s, z->a[7]);
    z->a[7] += 4;
    z->cyc += 40;
}

static void put_jmp(segacd *s, uint32_t at, uint32_t to) {
    sub_write16(s, at, 0x4EF9);
    swr32(s, at + 2, to);
}

static void sub_boot(segacd *s, const uint8_t *sp, uint32_t sp_size) {
    // vectors
    swr32(s, 0, SUB_STACK);
    swr32(s, 4, STUB_BOOT);
    for (int v = 2; v < 64; v++) swr32(s, (uint32_t)v * 4, STUB_RTE);
    for (int l = 1; l <= 4; l++) swr32(s, (uint32_t)(24 + l) * 4, J_LEVEL1 + (uint32_t)(l - 1) * 6);
    for (int t = 0; t < 16; t++) swr32(s, (uint32_t)(32 + t) * 4, J_TRAP0 + (uint32_t)t * 6);
    sub_write16(s, STUB_RTE, 0x4E73);
    // the jump table: everything to RTE first
    for (uint32_t a = 0x5F0A; a < 0x5FF0; a += 6) put_jmp(s, a, STUB_RTE);
    put_jmp(s, 0x5F0A, HOST_BASE + 2 * H_SETJMPTBL);
    put_jmp(s, J_WAITVSYNC, HOST_BASE + 2 * H_WAITVSYNC);
    put_jmp(s, J_BURAM, HOST_BASE + 2 * H_BURAM);
    put_jmp(s, J_CDBOOT, HOST_BASE + 2 * H_CDBOOT);
    put_jmp(s, J_CDBIOS, HOST_BASE + 2 * H_CDBIOS);
    // the SP: name, flags, ..., at +0x18 the offset of its call table (word offsets from the table)
    for (uint32_t i = 0; i < sp_size && 0x6000 + i < 0x80000; i++) s->prg[0x6000 + i] = sp[i];
    uint32_t table = 0x6000 + srd32(s, 0x6018);
    for (int k = 0; k < 4; k++) {
        uint16_t off = sub_read16(s, table + (uint32_t)k * 2);
        put_jmp(s, J_USER0 + (uint32_t)k * 6, off ? table + off : STUB_RTE);
    }
    // level 2 (from the main CPU, its VBlank): the user's VBlank call
    static const uint16_t lvl2[] = {0x48E7, 0xFFFE, 0x4EB8, J_USER2, 0x4CDF, 0x7FFF, 0x4E73};
    for (unsigned i = 0; i < sizeof lvl2 / 2; i++) sub_write16(s, STUB_LEVEL2 + i * 2, lvl2[i]);
    put_jmp(s, J_LEVEL2, STUB_LEVEL2);
    // boot: init, then main (again if it returns)
    static const uint16_t boot[] = {0x4EB8, J_USER0, 0x4EB8, J_USER1, 0x60FA};
    for (unsigned i = 0; i < sizeof boot / 2; i++) sub_write16(s, STUB_BOOT + i * 2, boot[i]);
    m68k *z = &s->sub;
    z->a[7] = SUB_STACK;
    z->pc = STUB_BOOT;
    set_sr(z, 0x2000);
    s->int_mask = 0x04;
}

// ---------------------------------------------------------------------------
// Running

static void missed_add(segacd *s, int cpu, uint32_t key) {
    s->ran[cpu][(key >> 11) & 0x1FFF] = 1;
    if (s->missed_count[cpu] * 2 >= s->missed_cap) return;
    uint32_t *m = s->missed[cpu];
    uint32_t h = (key * 2654435761u) & (uint32_t)(s->missed_cap - 1);
    while (m[h] && m[h] != key + 1) h = (h + 1) & (uint32_t)(s->missed_cap - 1);
    if (!m[h]) { m[h] = key + 1; s->missed_count[cpu]++; }
}

// what each CPU's recompiled code may come from
static int main_code_at(segacd *s, uint32_t a) { return a >= 0xFF0000 || (a >= 0x200000 && a < 0x240000 && !s->mode_1m); }
static int sub_code_at(segacd *s, uint32_t a) { return (a >= 0x6000 && a < 0x80000) || (a >= 0x80000 && a < 0xC0000 && !s->mode_1m); }

static void sub_step(segacd *s) {
    m68k *z = &s->sub;
    sub_take_interrupts(z);
    if (z->stopped) { z->cyc += 4; return; }
    if (z->pc >= HOST_BASE && z->pc < HOST_END) { host_service(s); return; }
    s->interp_sub++;
    if (s->native_wanted && sub_code_at(s, z->pc)) missed_add(s, 1, z->pc);
    m68k_exec(z);
}

static void sub_fallback(m68k *z) { sub_step((segacd *)z->userdata); }
static void main_fallback(m68k *z) {
    md *m = (md *)z->userdata;
    segacd *s = (segacd *)m->ext;
    if (!z->stopped) {
        s->interp_main++;
        if (s->native_wanted && main_code_at(s, z->pc)) missed_add(s, 0, z->pc);
    }
    md_cpu_step(z);
}
static int no_bank(m68k *z) { (void)z; return 0; }

static void run_sub(segacd *s, unsigned long until) {
    m68k *z = &s->sub;
    if (!s->sub_running || s->sub_busreq) { if (z->cyc < until) z->cyc = until; return; }
    while (z->cyc < until) {
        if (s->timer && z->cyc >= s->timer_next) {
            s->timer_next += (unsigned long)(s->timer + 1) * 384;
            s->timer_pending = 1;
            update_sub_irq(s);
        }
        if (s->gfx_end && z->cyc >= s->gfx_end) {
            s->gfx_end = 0;
            s->gfx_pending = 1;
            update_sub_irq(s);
        }
        unsigned long slice = until;
        if (s->timer && s->timer_next < slice) slice = s->timer_next;
        if (s->gfx_end && s->gfx_end < slice) slice = s->gfx_end;
        if (s->sub_ok) ((m68k_run_fn)s->sub_native.run)(z, slice);
        else while (z->cyc < slice) sub_step(s);
    }
    drive_catch_up(s);
}

static void ram_written(void *u, uint32_t off) {
    segacd *s = (segacd *)u;
    mark(&s->md->cpu, s->main_code, 0xFF0000 | off);
}

// ---------------------------------------------------------------------------
// Recompiling, from memory as it is now

static int fetch_main(void *u, uint32_t a) {
    segacd *s = (segacd *)u;
    if (!main_code_at(s, a) || !main_code_at(s, a + 1)) return -1;
    s->main_code[a >> 3] |= (uint8_t)(3 << (a & 7));
    if ((a & 7) == 7) s->main_code[(a + 1) >> 3] |= 1;
    if (a >= 0xFF0000) return s->md->ram[a & 0xFFFF] << 8 | s->md->ram[(a + 1) & 0xFFFF];
    return s->wram[a & 0x3FFFF] << 8 | s->wram[(a + 1) & 0x3FFFF];
}

static int fetch_sub(void *u, uint32_t a) {
    segacd *s = (segacd *)u;
    if (!sub_code_at(s, a) || !sub_code_at(s, a + 1)) return -1;
    s->sub_code[a >> 3] |= (uint8_t)(3 << (a & 7));
    if ((a & 7) == 7) s->sub_code[(a + 1) >> 3] |= 1;
    if (a < 0x80000) return s->prg[a] << 8 | s->prg[a + 1];
    return s->wram[a & 0x3FFFF] << 8 | s->wram[(a + 1) & 0x3FFFF];
}

static int build(segacd *s, int cpu, const uint32_t *entries, int n, pg_native *out) {
    pg_m68k_config mc;
    memset(&mc, 0, sizeof mc);
    mc.fetch16 = cpu ? fetch_sub : fetch_main;
    mc.user = s;
    mc.entries = entries;
    mc.entry_count = n;
    mc.check_every_instruction = 1;  // stop where the interpreter would: the two CPUs stay in step
    mc.guard = 1;
    pg_recomp_result res;
    if (pg_m68k_recompile(&mc, &res)) return 0;
    pg_native_hooks hooks = {cpu ? (void *)sub_fallback : (void *)main_fallback, (void *)no_bank,
                             cpu ? (void *)sub_take_interrupts : (void *)md_cpu_take_interrupts};
    int rc = pg_native_build(out, pg_m68krt_text, pg_m68k_prelude, res.source, &hooks);
    s->translated[cpu] = res.instructions;
    free(res.source);
    return rc == 0;
}

static void recompile_cpu(segacd *s, int cpu) {
    m68k *z = cpu ? &s->sub : &s->md->cpu;
    uint8_t *code = cpu ? s->sub_code : s->main_code, *dirty = cpu ? s->sub_dirty : s->main_dirty;
    uint32_t *e = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(s->nhints + s->missed_count[cpu] + 1));
    if (!e) return;
    int n = 0;
    for (int i = 0; i < s->nhints; i++) {
        uint32_t h = s->hints[i];
        if ((int)(h >> 31) != cpu) continue;
        h &= 0xFFFFFF;
        if (s->ran[cpu][(h >> 11) & 0x1FFF]) e[n++] = h;
    }
    for (int i = 0; i < s->missed_cap; i++) if (s->missed[cpu][i]) e[n++] = s->missed[cpu][i] - 1;
    if (cpu) { pg_native_free(&s->sub_native); s->sub_ok = 0; }
    else { pg_native_free(&s->md->native); s->md->native_ok = 0; }
    z->codemap_on = 0;
    memset(code, 0, 0x200000);
    memset(dirty, 0, 0x200000);
    z->dirty_count = 0;
    int ok = n ? build(s, cpu, e, n, cpu ? &s->sub_native : &s->md->native) : 0;
    free(e);
    if (!ok) return;
    if (cpu) s->sub_ok = 1; else s->md->native_ok = 1;
    z->codemap_on = 1;
    s->compiled_missed[cpu] = s->missed_count[cpu];
}

int segacd_recompile(segacd *s, const uint32_t *hints, int count) {
    free(s->hints);
    s->hints = count > 0 ? (uint32_t *)malloc(sizeof(uint32_t) * (size_t)count) : NULL;
    s->nhints = s->hints ? count : 0;
    if (s->hints) memcpy(s->hints, hints, sizeof(uint32_t) * (size_t)count);
    s->native_wanted = 1;
    s->next_compile = s->frames + 30;
    snprintf(s->status, sizeof s->status, "Interpreter until the game's code has loaded");
    return 1;
}

int segacd_take_missed(segacd *s, uint32_t *out, int max) {
    int c = 0;
    for (int cpu = 0; cpu < 2; cpu++)
        for (int i = 0; i < s->missed_cap && c < max; i++)
            if (s->missed[cpu][i]) out[c++] = (s->missed[cpu][i] - 1) | (cpu ? 0x80000000u : 0);
    return c;
}

static void ext_line(void *u, int line, unsigned long main_end) {
    segacd *s = (segacd *)u;
    if (line == MD_H) s->vsync_flag = 1;
    run_sub(s, (unsigned long)((double)main_end * s->sub_per_main));
}

// ---------------------------------------------------------------------------
// Sound: PCM and CD audio, mixed into the Mega Drive's 48 kHz output

static int16_t pcm_sample(segacd *s) {
    if (!s->pcm_enable) return 0;
    int32_t l = 0, r = 0;
    for (int i = 0; i < 8; i++) {
        scd_pcm_channel *c = &s->pcm[i];
        if (!c->on) continue;
        uint8_t b = s->pcm_ram[(c->addr >> 11) & 0xFFFF];
        if (b == 0xFF) {
            c->addr = (uint32_t)(c->ls_hi << 8 | c->ls_lo) << 11;
            b = s->pcm_ram[(c->addr >> 11) & 0xFFFF];
            if (b == 0xFF) continue;
        }
        int v = (b & 0x80) ? (b & 0x7F) : -(b & 0x7F);
        v *= c->env;
        l += (v * (c->pan & 15)) >> 5;
        r += (v * (c->pan >> 4)) >> 5;
        c->addr = (c->addr + c->fd) & 0x7FFFFFF;
    }
    int32_t m = (l + r) / 2;
    if (m > 32767) m = 32767;
    if (m < -32768) m = -32768;
    return (int16_t)m;
}

static int16_t cdda_sample(segacd *s) {
    if (!s->cdda_playing) return 0;
    s->cdda_frac += 44100.0 / OUT_RATE;
    while (s->cdda_frac >= 1.0) {
        s->cdda_frac -= 1.0;
        s->cdda_pos++;
        if (s->cdda_pos >= 588 || !s->cdda_have) {
            if (s->cdda_lba >= s->cdda_end) {
                if (s->cdda_repeat) s->cdda_lba = s->cdda_loop_lba;
                else { s->cdda_playing = 0; return 0; }
            }
            s->cdda_have = read_audio(s, s->cdda_lba++, s->cdda_buf);
            s->cdda_pos = 0;
        }
    }
    int32_t v = (s->cdda_buf[s->cdda_pos * 2] + s->cdda_buf[s->cdda_pos * 2 + 1]) / 2;
    return (int16_t)(v * 3 / 4);
}

static void ext_audio(void *u, int16_t *out, int n) {
    segacd *s = (segacd *)u;
    for (int i = 0; i < n; i++) {
        s->pcm_frac += PCM_RATE / OUT_RATE;
        while (s->pcm_frac >= 1.0) { s->pcm_frac -= 1.0; s->pcm_prev = pcm_sample(s); }
        int32_t v = out[i] + s->pcm_prev / 2 + cdda_sample(s);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        out[i] = (int16_t)v;
    }
}

// ---------------------------------------------------------------------------

segacd *segacd_create(const char *cue, const char **error) {
    segacd *s = (segacd *)calloc(1, sizeof *s);
    if (!s) { *error = "Out of memory"; return NULL; }
    s->prg = (uint8_t *)calloc(0x80000, 1);
    s->wram = (uint8_t *)calloc(0x40000, 1);
    s->main_code = (uint8_t *)calloc(0x200000 + 8, 1);
    s->main_dirty = (uint8_t *)calloc(0x200000 + 8, 1);
    s->sub_code = (uint8_t *)calloc(0x200000 + 8, 1);
    s->sub_dirty = (uint8_t *)calloc(0x200000 + 8, 1);
    s->missed_cap = 1 << 17;
    s->missed[0] = (uint32_t *)calloc((size_t)s->missed_cap, sizeof(uint32_t));
    s->missed[1] = (uint32_t *)calloc((size_t)s->missed_cap, sizeof(uint32_t));
    if (!s->prg || !s->wram || !s->main_code || !s->main_dirty || !s->sub_code || !s->sub_dirty || !s->missed[0] || !s->missed[1]) {
        segacd_destroy(s);
        *error = "Out of memory";
        return NULL;
    }
    if (!load_cue(s, cue, error)) { segacd_destroy(s); return NULL; }
    uint8_t head[0x8000];
    for (int i = 0; i < 16; i++) read_data(s, (uint32_t)i, head + i * 2048);
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < sizeof head; i++) {
        crc ^= head[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
    }
    s->content_crc = ~crc;
    if (memcmp(head, "SEGADISCSYSTEM", 14)) { segacd_destroy(s); *error = "Not a Mega-CD / Sega CD disc (no SEGADISCSYSTEM header)"; return NULL; }
    uint32_t ip_off = (uint32_t)head[0x30] << 24 | head[0x31] << 16 | head[0x32] << 8 | head[0x33];
    uint32_t ip_size = (uint32_t)head[0x34] << 24 | head[0x35] << 16 | head[0x36] << 8 | head[0x37];
    uint32_t sp_off = (uint32_t)head[0x40] << 24 | head[0x41] << 16 | head[0x42] << 8 | head[0x43];
    uint32_t sp_size = (uint32_t)head[0x44] << 24 | head[0x45] << 16 | head[0x46] << 8 | head[0x47];
    if (ip_off + ip_size > sizeof head) ip_size = sizeof head - ip_off;
    if (sp_off >= sizeof head) { segacd_destroy(s); *error = "This disc's boot program is in an unusual place"; return NULL; }
    if (sp_off + sp_size > sizeof head) sp_size = sizeof head - sp_off;

    // the main side's "ROM": a SEGA header (md checks it) and exception vectors into the RAM jump table
    memcpy(s->bios + 0x100, "SEGA MEGA-CD    ", 16);
    memcpy(s->bios + 0x1F0, "JUE", 3);
    static const uint32_t ram_vec[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                       0, 0, 0xFFFD12, 0, 0xFFFD0C, 0, 0xFFFD06, 0};
    for (int v = 0; v < 64; v++) {
        uint32_t to = v < 32 ? ram_vec[v] : v < 48 ? 0xFFFD18 + (uint32_t)(v - 32) * 6 : 0;
        if (!to) to = 0x000300;
        s->bios[v * 4] = (uint8_t)(to >> 24); s->bios[v * 4 + 1] = (uint8_t)(to >> 16);
        s->bios[v * 4 + 2] = (uint8_t)(to >> 8); s->bios[v * 4 + 3] = (uint8_t)to;
    }
    s->bios[0] = 0x00; s->bios[1] = 0xFF; s->bios[2] = 0xFD; s->bios[3] = 0x00;  // SSP
    s->bios[0x300] = 0x4E; s->bios[0x301] = 0x73;  // rte

    s->md = md_create(s->bios, sizeof s->bios, error);
    if (!s->md) { segacd_destroy(s); return NULL; }
    md *m = s->md;
    m->ext = s;
    m->ext_read = ext_read;
    m->ext_write = ext_write;
    m->ext_line = ext_line;
    m->ext_audio = ext_audio;
    m->ext_ram_written = ram_written;
    m->ext_cpu_step = main_fallback;
    m->ext_watch_ram = 1;
    md_reset(m);
    m->cpu.dirtymap = s->main_dirty;
    s->sub_per_main = SUB_HZ / MAIN_HZ;

    // main: the RAM jump table, then the IP (from 0x200, past its security block)
    for (uint32_t a = 0xFD00; a < 0xFE00; a += 6) {
        m->ram[a] = 0x4E; m->ram[a + 1] = 0xF9;
        m->ram[a + 2] = 0; m->ram[a + 3] = 0; m->ram[a + 4] = 0x03; m->ram[a + 5] = 0x00;
    }
    uint32_t ip_end = ip_off + ip_size;
    for (uint32_t i = 0x200; i < ip_end && i - 0x200 < 0xF000; i++) m->ram[i - 0x200] = head[i];
    uint32_t start = 0;
    if (head[0x208] == 0x60 && head[0x209] == 0x00) start = 0x20A + (uint32_t)(int16_t)(head[0x20A] << 8 | head[0x20B]) - 0x200;
    else if (head[0x208] == 0x60) start = 0x20A + (uint32_t)(int8_t)head[0x209] - 0x200;
    m->cpu.pc = 0xFF0000 + start;
    m->cpu.a[7] = 0xFFFD00;
    set_sr(&m->cpu, 0x2000);  // the BIOS enters the IP with interrupts open
    m->reg[1] = 0x04;

    // sub
    m68k *z = &s->sub;
    z->userdata = s;
    z->read8 = c_read8;
    z->read16 = c_read16;
    z->write8 = c_write8;
    z->write16 = c_write16;
    m68k_reset(z);
    z->dirtymap = s->sub_dirty;
    sub_boot(s, head + sp_off, sp_size);
    s->sub_running = 1;
    s->ret = 1;
    s->fader = 0x400;
    return s;
}

void segacd_destroy(segacd *s) {
    if (!s) return;
    if (s->md) md_destroy(s->md);
    FILE *closed[SCD_MAX_TRACKS] = {0};
    int nc = 0;
    for (int i = 0; i < s->tracks; i++) {
        int seen = 0;
        for (int k = 0; k < nc; k++) if (closed[k] == s->track[i].file) seen = 1;
        if (!seen && s->track[i].file) { fclose(s->track[i].file); closed[nc++] = s->track[i].file; }
    }
    pg_native_free(&s->sub_native);
    free(s->prg);
    free(s->wram);
    free(s->main_code);
    free(s->main_dirty);
    free(s->sub_code);
    free(s->sub_dirty);
    free(s->missed[0]);
    free(s->missed[1]);
    free(s->hints);
    free(s);
}

int segacd_run_frame(segacd *s, uint32_t *pixels, int16_t *audio) {
    s->frames++;
    int n = md_run_frame(s->md, pixels, audio);
    // code loaded or unpacked since the last compile has run on the interpreter: translate it too
    if (s->native_wanted && s->frames >= s->next_compile) {
        unsigned long steps = s->interp_main + s->interp_sub;
        for (int cpu = 0; cpu < 2; cpu++) {
            m68k *z = cpu ? &s->sub : &s->md->cpu;
            int ok = cpu ? s->sub_ok : s->md->native_ok;
            if (s->missed_count[cpu] > s->compiled_missed[cpu] + 64 || (!ok && s->missed_count[cpu]) ||
                (z->dirty_count && steps > s->compiled_steps + 300000)) {
                recompile_cpu(s, cpu);
                s->compiles++;
            }
        }
        s->compiled_steps = steps;
        s->next_compile = s->frames + 120;
        snprintf(s->status, sizeof s->status, "Recompiled %d main and %d sub 68000 instructions", s->translated[0], s->translated[1]);
    }
    return n;
}

void segacd_set_pads(segacd *s, uint32_t pad1, uint32_t pad2) { md_set_pads(s->md, pad1, pad2); }

uint8_t segacd_peek(segacd *s, uint32_t a) {
    if (a >= 0xE00000) return s->md->ram[a & 0xFFFF];
    if (a >= 0xC00000 && a < 0xC10000) return s->md->vram[a & 0xFFFF];  // video RAM, for telling screens apart
    if (a >= 0x200000 && a < 0x240000) return s->wram[a & 0x3FFFF];
    return 0;
}
