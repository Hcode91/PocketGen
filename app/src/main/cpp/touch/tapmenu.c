// See tapmenu.h.
#include "tapmenu.h"

#include <stdlib.h>
#include <string.h>

#define HOLD 3       // frames a key is held
#define GAP 5        // frames between presses (games react on presses)
#define MAX_STEPS 48 // cursor moves before giving up on an item

enum { IDLE, DECIDE, HOLDING, WAITING, POINTING };

typedef struct {
    void *board;
    const tm_game *game;
    tm_peek_fn peek;
    int state, after, left, steps, away, settled;
    const tm_menu *menu;   // menu of the job in hand
    const tm_item *item;   // item being walked to (NULL for a plain press)
    uint32_t keys;         // keys being held / of a plain press
    int target, target2;   // cursor values being walked to
    int pending_tap, tap_x, tap_y;  // pending_tap: frames left to find a menu for it
} tm_engine;

static tm_engine engines[8];

static tm_engine *find(void *board) {
    for (int i = 0; i < 8; i++) if (engines[i].board == board && board) return &engines[i];
    return NULL;
}

int tm_attach(void *board, const char *content_id, tm_peek_fn peek) {
    tm_detach(board);
    for (int g = 0; g < tm_game_count; g++)
        if (!strcmp(tm_games[g].content_id, content_id))
            for (int i = 0; i < 8; i++)
                if (!engines[i].board) {
                    memset(&engines[i], 0, sizeof engines[i]);
                    engines[i].board = board;
                    engines[i].game = &tm_games[g];
                    engines[i].peek = peek;
                    return 1;
                }
    return 0;
}

void tm_detach(void *board) {
    tm_engine *e = find(board);
    if (e) memset(e, 0, sizeof *e);
}

void tm_tap(void *board, int x, int y) {
    tm_engine *e = find(board);
    if (!e) return;
    e->pending_tap = 30;  // some games flicker between screens; wait for the menu a little
    e->tap_x = x;
    e->tap_y = y;
}

static int matches(tm_engine *e, const tm_menu *m) {
    for (int i = 0; i < m->nwhen; i++) {
        const tm_cond *c = &m->when[i];
        int eq = (e->peek(e->board, c->addr) & c->mask) == c->value;
        if (c->not_equal ? eq : !eq) return 0;
    }
    return 1;
}

static const tm_menu *active(tm_engine *e) {
    for (int i = 0; i < e->game->nmenus; i++)
        if (matches(e, &e->game->menus[i])) return &e->game->menus[i];
    return NULL;
}

const char *tm_active(void *board) {
    tm_engine *e = find(board);
    if (!e) return NULL;
    const tm_menu *m = active(e);
    return m ? m->name : NULL;
}

static const tm_item *item_at(const tm_menu *m, int x, int y) {
    const tm_item *best = NULL;
    long bestd = 28L * 28L;  // fingers are wider than menu text
    for (int i = 0; i < m->nitems; i++) {
        const tm_item *it = &m->items[i];
        int dx = x < it->x0 ? it->x0 - x : x > it->x1 ? x - it->x1 : 0;
        int dy = y < it->y0 ? it->y0 - y : y > it->y1 ? y - it->y1 : 0;
        long d = (long)dx * dx + (long)dy * dy;
        if (d < bestd) { bestd = d; best = it; }
    }
    return best;
}

static uint32_t hold(tm_engine *e, uint32_t keys, int after) {
    e->keys = keys;
    e->after = after;
    e->state = HOLDING;
    e->left = (e->menu && e->menu->hold ? e->menu->hold : HOLD) - 1;
    return keys;
}

uint32_t tm_frame(void *board) {
    tm_engine *e = find(board);
    if (!e) return 0;
    if (e->pending_tap) {
        const tm_menu *m = active(e);
        e->pending_tap = m ? 0 : e->pending_tap - 1;
        if (m && m->pointer) {
            e->menu = m;
            e->item = NULL;
            e->steps = 0;
            e->away = 0;
            e->target = (e->tap_x - m->ptr_x0) >> m->ptr_xshift;
            e->target2 = e->tap_y - m->ptr_y0;
            e->state = POINTING;
        } else if (m) {
            const tm_item *it = item_at(m, e->tap_x, e->tap_y);
            e->menu = m;
            e->steps = 0;
            e->away = 0;
            e->settled = 0;
            if (it && it->value >= 0) {
                e->item = it; e->keys = 0; e->state = DECIDE;
                e->target = it->value;
                e->target2 = it->value2;
                int base = 0;
                if (m->scroll_wrap || m->scroll_cols) {
                    base = e->peek(e->board, m->scroll);
                    base = m->scroll_shift >= 0 ? base >> m->scroll_shift : base << -m->scroll_shift;
                }
                if (m->scroll_wrap && it->value2 >= 0)
                    e->target2 = (it->value2 + base) % m->scroll_wrap;
                if (m->scroll_cols) e->target = it->value + base;
                if (it->bits && m->cursor != TM_NONE) {
                    int cur = e->peek(e->board, m->cursor) & m->mask;
                    e->target = (cur & ~it->bits) | (it->value & it->bits);
                }
                if (m->prime) (void)hold(e, m->prime, DECIDE);
            }
            else if (it || m->anywhere) { e->item = NULL; e->keys = it ? it->keys : m->anywhere; e->state = DECIDE; }
        }
    }
    switch (e->state) {
    case HOLDING:
        if (e->left > 0) { e->left--; return e->keys; }
        e->state = WAITING;
        e->left = GAP - 1;
        return 0;
    case WAITING:
        if (e->left > 0) { e->left--; return 0; }
        e->state = e->after;
        return 0;
    case POINTING: {
        // Steer with the keys held, looking at the pointer every frame.
        const tm_menu *m = e->menu, *now = active(e);
        if (!now || strcmp(now->name, m->name) || ++e->steps > 600) { e->state = IDLE; return 0; }
        int dx = e->target - e->peek(e->board, m->cursor);
        int dy = e->target2 - e->peek(e->board, m->cursor2);
        uint32_t keys = 0;
        if (dx > 2) keys |= m->next; else if (dx < -2) keys |= m->prev;
        if (dy > 2) keys |= m->next2; else if (dy < -2) keys |= m->prev2;
        if (keys) return keys;
        e->state = WAITING;  // let it come to rest, then confirm
        e->left = GAP;
        e->after = DECIDE;
        e->item = NULL;
        e->keys = m->confirm;
        return 0;
    }
    case DECIDE: {
        if (!e->item) return hold(e, e->keys, IDLE);
        const tm_menu *m = e->menu;
        // Some games look different while the cursor moves; wait a little for the
        // menu to come back before deciding it went away.
        const tm_menu *now = active(e);
        if (!now || strcmp(now->name, m->name)) {
            if (++e->away > 40) e->state = IDLE;
            return 0;
        }
        e->away = 0;
        const tm_item *it = e->item;
        uint32_t key = 0;
        if (m->cursor != TM_NONE && it->value >= 0) {
            int v = -1;
            if (m->span > 1) {
                for (int i = 0; i < m->span && v < 0; i++)
                    if (e->peek(e->board, m->cursor + (uint32_t)i) == m->marker) v = i;
                if (v < 0) { e->state = IDLE; return 0; }  // no cursor showing
            } else {
                v = e->peek(e->board, m->cursor) & m->mask;
            }
            if (m->cols) {
                int row = v / m->cols;
                v %= m->cols;
                if (row < e->target2) key = m->next2;
                else if (row > e->target2) key = m->prev2;
            }
            if (key) {}
            else if (v < e->target) key = m->next;
            else if (v > e->target) key = m->prev;
        }
        if (!key && m->cursor2 != TM_NONE && it->value2 >= 0) {
            int v = e->peek(e->board, m->cursor2) & m->mask2;
            // a list index that counts in steps, read through the same shift as the scroll
            if (m->scroll_wrap && m->cursor2 == m->scroll && m->scroll_shift > 0) v >>= m->scroll_shift;
            if (m->wrap_walk && m->scroll_wrap) {
                int ahead = ((e->target2 - v) % m->scroll_wrap + m->scroll_wrap) % m->scroll_wrap;
                if (ahead) key = ahead <= m->scroll_wrap / 2 ? m->next2 : m->prev2;
            } else if (v < e->target2) key = m->next2;
            else if (v > e->target2) key = m->prev2;
        }
        if (!key) {
            uint32_t pick = m->confirm | it->keys;
            if (!pick) { e->state = IDLE; return 0; }
            if (m->settle && !e->settled) {
                e->settled = 1;
                e->state = WAITING;
                e->after = DECIDE;
                e->left = m->settle;
                return 0;
            }
            return hold(e, pick, IDLE);
        }  // on the item: pick it
        if (++e->steps > MAX_STEPS) { e->state = IDLE; return 0; }
        e->settled = 0;
        return hold(e, key, DECIDE);
    }
    }
    return 0;
}
