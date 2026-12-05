// A DOS PC for PocketGen: an 8086 at 4.77 MHz with DOS, BIOS and mouse
// services provided by the host (no DOS or BIOS code is needed), an 8253
// timer, 8259 interrupt controller, keyboard, PC speaker and a Tandy 1000
// style display (CGA text and Tandy 16-colour graphics) with its 3-voice
// sound chip. The game's own files come from a host folder.
// Written for PocketGen.
#ifndef PG_DOS_H
#define PG_DOS_H

#include <stdint.h>
#include <stdio.h>

#include "../recomp/native.h"
#include "../x86/x86.h"
#include "sn76489.h"
#include "vga.h"
#include "opl2.h"

#define DOS_W 640
#define DOS_H 200
#define DOS_AUDIO_RATE 48000
#define DOS_MAX_SAMPLES 1024
#define DOS_MAX_FILES 20
#define DOS_KEYQ 64

typedef struct {
    uint16_t seg, size, owner;  // paragraphs; owner 0 = free
} dos_block;

typedef struct {
    uint16_t psp, ss, sp;       // the parent, and its stack at the INT 21h EXEC call
    uint32_t dta;
} exec_frame;

typedef struct dos {
    x86 cpu;
    uint8_t *mem;               // 1 MB
    char root[512];             // host folder holding the game's files
    char exe[64];               // program file name as DOS sees it
    char disks[8][64];          // subfolders that stand for floppy disks
    int ndisks, disk;           // which one is "in the drive"

    // DOS state
    dos_block blocks[64];
    int nblocks;
    uint16_t psp;
    uint32_t code_lo, code_hi;  // the loaded program image (linear), what gets recompiled
    uint32_t dta;               // linear
    FILE *files[DOS_MAX_FILES];
    char find_dir[512], find_pat[16];
    int find_index;
    int exited;
    exec_frame exec_stack[4];
    int exec_depth;
    uint16_t ret_code;
    uint8_t last_error;

    // PIC
    uint8_t irr, isr, imr;
    int icw_step;
    // PIT
    uint16_t pit_reload[3];
    uint8_t pit_mode[3], pit_access[3], pit_lohi[3], pit_latched[3];
    uint16_t pit_latch[3];
    unsigned long pit_start[3];
    unsigned long next_irq0;
    uint8_t port61;
    // keyboard
    uint8_t keyq[DOS_KEYQ];
    int keyq_head, keyq_tail;
    uint8_t port60;
    uint8_t pending_scan;       // second half of an extended key for DOS reads
    uint32_t prev_inputs;
    uint32_t keymap[24];        // input bit | scancode << 16 | second scancode << 24
    int nkeymap;
    int no_joystick;
    int has_menus;              // tap-to-pick menus attached (jni_dos.c)
    uint32_t joy_fire;          // input bits that press joystick button 1
    unsigned long joy_start;    // last write to the game port
    unsigned long joy_reads;
    // video (Tandy 1000 / CGA)
    uint8_t mode;               // BIOS mode
    uint8_t mode_ctrl, color_sel, va_index, va[32], crtc_index, crtc[32];
    uint8_t page_reg;
    pg_vga vga;                 // EGA / VGA modes (0D-13)
    // sound
    pg_sn76489 psg;
    pg_opl2 *opl;               // AdLib at 388h/389h
    double opl_phase;           // OPL samples owed, in fractions
    int32_t opl_last;
    unsigned long psg_next_tick;
    double sample_clock;
    int32_t acc;
    int acc_n;
    float dc_prev_in, dc_prev_out;
    int16_t samples[DOS_MAX_SAMPLES];
    int sample_count;

    int speed;
    long trace;
    int trace_hle;              // debugging: print every host service call                 // debugging: instructions left to print                  // CPU clock as a multiple of 4.77 MHz
    unsigned long frames;
    unsigned long frame_start;
    unsigned long hle_calls;
    unsigned long stat16[256], stat21[256];  // debugging: service use
    uint32_t frame[DOS_W * DOS_H];

    // recompiled code
    pg_native native;
    int native_ok;
    int native_wanted;          // dos_recompile was asked for
    int dyn;                    // dynamic code: recompile what runs, from memory
    uint8_t *codemap;           // bytes the current translation was made from
    uint8_t *dirtymap;          // ... and those changed since
    uint8_t ran_pages[512];     // 256-byte pages where code has run (dynamic code)
    unsigned long compiled_steps;
    uint32_t *hints;            // learned entry points, kept for recompiles
    int nhints;
    int compiled_missed;        // missed_count at the last compile
    unsigned long next_compile; // frame
    int compiles, code_changes; // statistics
    int translated;
    unsigned long interp_steps;
    uint32_t *missed;           // learned CS:IP keys run by the interpreter (open hash set)
    int missed_cap, missed_count;
    char status_text[1200];
    char log[2048];
} dos;

// Inputs: touch buttons mapped to PC keys. Up/Down also send Q/Z and
// Select sends Enter and Tab, so whichever player the game gives the
// keyboard to answers (MicroLeague Wrestling: player 1 uses Q/Z/Tab, player 2
// the arrows and Enter). The d-pad and Select also drive joystick A.
enum {
    DOS_UP = 1, DOS_DOWN = 2, DOS_LEFT = 4, DOS_RIGHT = 8,
    DOS_SELECT = 16, DOS_ESC = 32, DOS_F1 = 64, DOS_F2 = 128, DOS_F3 = 256, DOS_F4 = 512, DOS_F5 = 1024,
    DOS_DISK = 2048,  // put the next disk folder in the drive, then press F1
    DOS_KEY1 = 4096, DOS_KEY2 = 8192,
};

// Per-game keys: each entry is an input bit (low 16 bits) with up to two
// scancodes (bits 16-23 and 24-31) it holds down. The default is the table
// above. The joystick (d-pad, fire on DOS_SELECT) can be left unplugged.
void dos_set_keymap(dos *s, const uint32_t *keys, int n);
void dos_set_joystick(dos *s, int on);

// root: folder with the game's files; exe: the program to run (e.g. "MLW2.EXE").
dos *dos_create(const char *root, const char *exe, const char **error);
void dos_destroy(dos *s);
// Dynamic code (packed or loaded programs): the recompiler translates code as
// it is found in memory, recompiling while new code runs; a write to
// translated code hands that code back to the interpreter until then. Call
// before dos_recompile.
void dos_set_dynamic_code(dos *s, int on);
// 0: 8088 (the default); 1: 80286 in real mode (186/286 instructions).
// Call before the first frame, and before dos_recompile.
void dos_set_cpu(dos *s, int model);
// Runs the CPU `speed` times as fast as the PC's 4.77 MHz (call before the first frame).
void dos_set_speed(dos *s, int speed);
int dos_recompile(dos *s, const uint32_t *extra, int extra_count);
void dos_set_inputs(dos *s, uint32_t bits);
// Queues a raw scancode (set 1, make or break).
void dos_key(dos *s, uint8_t scancode);
int dos_run_frame(dos *s, uint32_t *pixels, int16_t *audio);
int dos_take_missed(dos *s, uint32_t *out, int max);
// A tap on the picture at (x, y) in DOS_W x DOS_H coordinates (dos_touch.c).
void dos_touch(dos *s, int x, int y);
// Disk folders (e.g. match disks) and swapping them.
int dos_disk_count(dos *s);
const char *dos_disk_name(dos *s);
void dos_next_disk(dos *s);
#endif
