// PocketGen Z80 static recompiler.
//
// Walks a game's Z80 code from its entry points, then writes C source with one
// labelled, constant-folded translation per reachable instruction. The C is
// compiled on the device (TinyCC) into a pg_run() function that runs the game
// natively, handing control to the interpreter only for code it could not see
// ahead of time (RAM, or entry points first reached through computed jumps).
#ifndef PG_Z80RECOMP_H
#define PG_Z80RECOMP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A banked region of the address space, e.g. 0xA000-0xDFFF with 2 ROM banks.
typedef struct {
    uint16_t lo, hi;  // inclusive
    int banks;
} pg_window;

// Code addresses are keyed as (bank_id << 16) | address, where bank_id is 0
// outside any window and (bank + 1) inside the window.
#define PG_KEY(bank_id, addr) ((((uint32_t)(bank_id)) << 16) | (uint16_t)(addr))

typedef struct {
    // Returns the ROM byte at addr as seen with the given window bank selected,
    // or -1 when addr is not ROM (RAM, I/O, unmapped). bank is ignored outside
    // the window.
    int (*fetch)(void *user, int bank, uint16_t addr);
    void *user;

    const pg_window *window;  // NULL when the board has no banked window
    // Entry points. A key with bank_id 0 inside the window means "every bank".
    const uint32_t *entries;
    int entry_count;

    // Test builds: check the cycle budget before every instruction so runs stop
    // on exactly the same instruction as the interpreter would.
    int check_every_instruction;
    // Re-dispatch after OUT instructions (needed when OUT can switch banks).
    int dispatch_after_out;
    // Boards whose bank registers sit in the memory map (e.g. Sega's mapper at
    // $FFFC-$FFFF): after any store in windowed code that may land at or above
    // this address, check the bank is still the one the code was built for.
    // 0 disables.
    uint16_t bank_write_lo;
    // Check for interrupts after every instruction, exactly where the
    // interpreter does (including EI's one-instruction delay). Needed when
    // interrupts are level-triggered from mid-frame events.
    int irq_every_instruction;
} pg_recomp_config;

typedef struct {
    char *source;        // malloc'd C source; caller frees
    size_t length;
    int instructions;    // instructions translated
} pg_recomp_result;

// Returns 0 on success.
int pg_z80_recompile(const pg_recomp_config *cfg, pg_recomp_result *out);

// The C prelude every generated file needs after z80rt.h (helper functions and
// the external symbols the generated code calls back into).
extern const char pg_z80_prelude[];

#ifdef __cplusplus
}
#endif
#endif
