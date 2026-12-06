// Tap-to-pick for game menus: a tap on a menu item becomes the presses that
// move the game's own cursor there and confirm it. Each game's menus are
// described by where the game keeps its cursor in RAM and where the items are
// on screen (menus.c). Matches are still played on the pad and buttons.
#ifndef PG_TAPMENU_H
#define PG_TAPMENU_H

#include <stdint.h>

#define TM_NONE 0xFFFFFFFFu

typedef struct {
    uint32_t addr;
    uint8_t mask, value;
    uint8_t not_equal;  // 1: the condition is (ram & mask) != value
} tm_cond;

typedef struct {
    int16_t x0, y0, x1, y1;  // game pixels
    int16_t value;           // cursor value that selects it (-1: no cursor, just press `keys`)
    int16_t value2;          // second cursor (grids kept as two variables), -1 if unused
    uint32_t keys;           // pressed when value < 0; or extra keys to confirm with
    uint8_t bits;            // nonzero: `value` only sets these cursor bits, the rest stay as they are
} tm_item;

typedef struct {
    const char *name;
    tm_cond when[4];
    int nwhen;
    uint32_t cursor, cursor2;  // RAM addresses, TM_NONE if unused
    uint8_t mask, mask2;
    uint8_t span;              // >1: the cursor is `span` bytes, one per item, the item's byte == `marker`
    uint8_t marker;
    uint8_t cols;              // >0: one cursor counts across a grid this wide; items give column, row
    uint8_t scroll_wrap;       // >0: lists that scroll; item value2 counts from the RAM byte at `scroll`,
    uint32_t scroll;           //     modulo scroll_wrap
    uint8_t scroll_cols;       // the list scrolls sideways instead: item value counts from `scroll`
    int8_t scroll_shift;       // the byte at `scroll` counts in steps of 1 << scroll_shift (negative: it
                               // counts pages of 1 << -scroll_shift items)
    uint32_t prev, next;       // keys that lower / raise the cursor value
    uint32_t prev2, next2;     // same for the second cursor
    uint32_t confirm;          // pressed once the cursor is on the tapped item (0: just move there)
    const tm_item *items;
    int nitems;
    uint32_t anywhere;         // pressed for a tap on no item (0: ignored)
    uint8_t hold;              // frames to hold each key (0: 3), for games that read the pad now and then
    uint8_t settle;            // frames to wait on the item before confirming (games that animate the pick)
    uint32_t prime;            // pressed once before walking, for games that only set the cursor once it moves
    uint8_t wrap_walk;         // with scroll_wrap: cursor2 wraps round too, so walk it the shorter way
    // Pointer screens: `cursor` and `cursor2` hold a pointer's x and y. A tap
    // anywhere steers the pointer to (tap x - ptr_x0) >> ptr_xshift,
    // tap y - ptr_y0 with the next/prev keys held, then presses confirm.
    uint8_t pointer, ptr_xshift;
    int16_t ptr_x0, ptr_y0;
} tm_menu;

typedef struct {
    const char *content_id;
    const tm_menu *menus;
    int nmenus;
} tm_game;

typedef uint8_t (*tm_peek_fn)(void *board, uint32_t addr);

// Attaches the menus for a game (by its content id) to a running board.
// Returns 1 if the game has any.
int tm_attach(void *board, const char *content_id, tm_peek_fn peek);
void tm_detach(void *board);
void tm_tap(void *board, int x, int y);
// Called once a frame before the board runs: the keys to hold this frame.
uint32_t tm_frame(void *board);
// The menu that matches the board's RAM right now (for tests), or NULL.
const char *tm_active(void *board);

extern const tm_game tm_games[];
extern const int tm_game_count;
#endif
