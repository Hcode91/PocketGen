// Touch for DOS games: a tap on the picture becomes the keys the game wants.
// Text screens: tapping a numbered choice ("2. Tandy") types its number.
// MicroLeague Wrestling: setup icons, the move list (player 1 on the
// keyboard: Q/Z move the bar, Tab picks) and tap-to-continue.
// Everything else: Enter.
#include <string.h>
#include <strings.h>

#include "dos.h"

static void press(dos *s, uint8_t sc) {
    dos_key(s, sc);
    dos_key(s, (uint8_t)(sc | 0x80));
}

static uint32_t rgb(const dos *s, int x, int y) { return s->frame[y * DOS_W + x] & 0xFFFFFF; }

static int count(const dos *s, int x0, int y0, int x1, int y1, uint32_t c) {
    int n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) n += rgb(s, x, y) == c;
    return n;
}

#define BLACK 0x000000u
#define LBLUE 0x5555FFu
#define YELLOW 0xFFFF55u
#define RED 0xAA0000u
#define GREY 0xAAAAAAu
#define WHITE 0xFFFFFFu

// Text mode: a tapped "N." or "N)" on that line (or the one next to it,
// fingers being wider than text) types N.
static int choice_on_row(dos *s, int row, int col) {
    int cols = s->mode >= 2 ? 80 : 40;
    if (row < 0 || row > 24) return -1;
    const uint8_t *line = s->mem + 0xB8000 + row * cols * 2;
    int best = -1, bestd = 1000;
    for (int c = 0; c + 1 < cols; c++) {
        uint8_t ch = line[c * 2], next = line[c * 2 + 2];
        if (ch >= '0' && ch <= '9' && (next == '.' || next == ')') && (c == 0 || line[c * 2 - 2] == ' ')) {
            // a choice runs from its number rightwards
            int d = col >= c ? col - c : (c - col) * 4;
            if (d < bestd) { bestd = d; best = ch; }
        }
    }
    return best;
}

static int touch_text(dos *s, int x, int y) {
    int cols = s->mode >= 2 ? 80 : 40;
    int row = y / 8, col = x * cols / DOS_W;
    int ch = choice_on_row(s, row, col);
    if (ch < 0) ch = choice_on_row(s, row + 1, col);
    if (ch < 0) ch = choice_on_row(s, row - 1, col);
    if (ch < 0) return 0;
    static const uint8_t digit_sc[10] = {0x0B, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A};
    press(s, digit_sc[ch - '0']);
    return 1;
}

// --- MicroLeague Wrestling ---------------------------------------------------

typedef struct { int x0, y0, x1, y1; } box;
static int in(box b, int x, int y) { return x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1; }

// Controller icons for each player, in the order F3/F4 cycles through them.
static const box p1_icons[4] = {{48, 130, 116, 164}, {132, 130, 200, 164}, {48, 166, 116, 200}, {132, 166, 200, 200}};
static const box p2_icons[4] = {{430, 130, 506, 164}, {514, 130, 592, 164}, {430, 166, 506, 200}, {514, 166, 592, 200}};

static int mlw_setup_screen(const dos *s) {
    return s->mode == 9 && count(s, 262, 178, 380, 193, LBLUE) > 900 && count(s, 48, 130, 200, 200, LBLUE) > 2000;
}

static int selected_icon(const dos *s, const box *icons) {
    int best = -1, most = 120;
    for (int i = 0; i < 4; i++) {
        int n = count(s, icons[i].x0, icons[i].y0, icons[i].x1, icons[i].y1, YELLOW);
        if (n > most) { most = n; best = i; }
    }
    return best;
}

static int mlw_setup(dos *s, int x, int y) {
    for (int p = 0; p < 2; p++) {
        const box *icons = p ? p2_icons : p1_icons;
        for (int i = 0; i < 4; i++) {
            if (!in(icons[i], x, y)) continue;
            int cur = selected_icon(s, icons);
            int n = cur < 0 ? 1 : (i - cur + 4) % 4;
            for (int k = 0; k < n; k++) press(s, p ? 0x3E : 0x3D);
            return 1;
        }
    }
    if (in((box){216, 130, 260, 164}, x, y)) { press(s, 0x1F); return 1; }   // S: sound
    if (in((box){380, 130, 424, 164}, x, y)) { press(s, 0x32); return 1; }   // M: music
    if (in((box){250, 170, 390, 198}, x, y)) { press(s, 0x3F); return 1; }   // F5: start
    if (in((box){268, 98, 372, 166}, x, y)) { press(s, 0x3C); return 1; }    // F2: time limit
    if (in((box){280, 42, 360, 82}, x, y)) {                                  // F1: match disk
        dos_next_disk(s);
        press(s, 0x3B);
        return 1;
    }
    return 0;
}

// Player 1's move list: rows of 8 lines in blocks separated by black lines,
// the current one red.
static int mlw_moves(dos *s, int x, int y) {
    if (s->mode != 9 || x >= 118) return 0;
    int rows_y[24], n = 0, current = -1, tapped = -1;
    int yy = 12;
    while (yy < 118 && n < 24) {
        if (count(s, 4, yy, 112, yy + 1, BLACK) > 90) { yy++; continue; }
        // a block: 8-line rows while the lines aren't black
        int top = yy;
        while (yy < 118 && count(s, 4, yy, 112, yy + 1, BLACK) <= 90) yy++;
        for (int r = top; r + 8 <= yy; r += 8) {
            int text = count(s, 4, r, 112, r + 8, GREY) + count(s, 4, r, 112, r + 8, WHITE);
            int red = count(s, 4, r, 112, r + 8, RED);
            int blue = count(s, 4, r, 112, r + 8, LBLUE);
            if (text < 20 || (blue + red) < 200) continue;
            if (red > 200) current = n;
            if (y >= r && y < r + 8) tapped = n;
            rows_y[n++] = r;
        }
    }
    (void)rows_y;
    if (n < 3 || current < 0) return 0;   // not choosing a move right now
    if (tapped < 0) return 1;             // in the panel but not on a move: ignore
    int d = tapped - current;
    for (int k = 0; k < (d > 0 ? d : -d); k++) press(s, d > 0 ? 0x2C : 0x10);  // Z down, Q up
    press(s, 0x0F);                                                             // Tab: do it
    return 1;
}

void dos_touch(dos *s, int x, int y) {
    if (x < 0 || y < 0 || x >= DOS_W || y >= DOS_H) return;
    if (s->mode <= 3) {
        if (!touch_text(s, x, y)) press(s, 0x1C);
        return;
    }
    if (!strcasecmp(s->exe, "MLW2.EXE")) {
        if (mlw_setup_screen(s)) {
            if (!mlw_setup(s, x, y)) press(s, 0x1C);
            return;
        }
        if (mlw_moves(s, x, y)) return;
    }
    press(s, 0x1C);
}
