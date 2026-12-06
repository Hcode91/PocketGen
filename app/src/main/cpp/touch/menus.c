// Menu layouts for tap-to-pick, by game (content id). See tapmenu.h.
// Coordinates are game pixels of PocketGen's picture; RAM addresses as the
// game's CPU sees them. Found by playing each game in tests/probe.
#include "tapmenu.h"

// key bits per system (as the boards take them)
#define NES_A 0x01
#define NES_B 0x02
#define NES_SELECT 0x04
#define NES_START 0x08
#define NES_UP 0x10
#define NES_DOWN 0x20
#define NES_LEFT 0x40
#define NES_RIGHT 0x80

#define WHEN1(a, v) .when = {{a, 0xFF, v, 0}}, .nwhen = 1
#define NO_CURSOR .cursor = TM_NONE, .cursor2 = TM_NONE
#define ITEMS(arr) .items = arr, .nitems = (int)(sizeof arr / sizeof arr[0])
#define PRESS(x0, y0, x1, y1, keys) {x0, y0, x1, y1, -1, -1, keys}
#define PICK(x0, y0, x1, y1, v) {x0, y0, x1, y1, v, -1, 0}

// ---------------------------------------------------------------------------
// Pro Wrestling (NES, 1986). $39: game state (2 title, 3 select, 5 match).
// Select screen: $104 is the 1/2 player cursor (SELECT toggles it); the
// player's wrestler is $18E (0-5, RIGHT/LEFT cycle it).

static const tm_item prowres_select[] = {
    PICK(70, 52, 200, 66, 0),               // 1 PLAYER GAME
    PICK(70, 68, 200, 82, 1),               // 2 PLAYER GAME
    PRESS(16, 100, 108, 212, NES_RIGHT),    // your wrestler: the next one
    PRESS(110, 140, 150, 172, NES_START),   // VS: start the match
};
static const tm_menu prowres[] = {
    {.name = "title", WHEN1(0x39, 2), NO_CURSOR, .anywhere = NES_START},
    {.name = "select", WHEN1(0x39, 3), .cursor = 0x104, .mask = 1, .cursor2 = TM_NONE,
     .prev = NES_SELECT, .next = NES_SELECT, ITEMS(prowres_select)},
};

// ---------------------------------------------------------------------------
// M.U.S.C.L.E. (NES, 1986). $1FF: screen (80 title, 81 select, 82 match,
// 85 game over). Title: $324 is the 1/2 player cursor (FF / 00, SELECT
// toggles). Select: eight wrestlers in a ring; $32E-$335 hold one byte each,
// 01 where the cursor is (81 once picked); RIGHT goes clockwise, A picks.

static const tm_item muscle_title[] = {
    PICK(30, 76, 180, 88, 0xFF),             // 1-PLAYER GAME
    PICK(30, 92, 180, 104, 0x00),            // 2-PLAYER GAME
};
#define MUSCLE_FACE(cx, cy, i) PICK(cx - 18, cy - 14, cx + 18, cy + 14, i)
static const tm_item muscle_select[] = {
    MUSCLE_FACE(128, 50, 0), MUSCLE_FACE(176, 73, 1), MUSCLE_FACE(192, 113, 2), MUSCLE_FACE(176, 153, 3),
    MUSCLE_FACE(128, 177, 4), MUSCLE_FACE(80, 153, 5), MUSCLE_FACE(64, 113, 6), MUSCLE_FACE(80, 73, 7),
};
static const tm_menu muscle[] = {
    {.name = "title", WHEN1(0x1FF, 0x80), .cursor = 0x324, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = NES_SELECT, .next = NES_SELECT, .confirm = NES_START, ITEMS(muscle_title), .anywhere = NES_START},
    {.name = "select", WHEN1(0x1FF, 0x81), .cursor = 0x32E, .span = 8, .marker = 0x01, .cursor2 = TM_NONE,
     .prev = NES_LEFT, .next = NES_RIGHT, .confirm = NES_A, ITEMS(muscle_select)},
    {.name = "game over", WHEN1(0x1FF, 0x85), NO_CURSOR, .anywhere = NES_START},
};

// ---------------------------------------------------------------------------
// WrestleMania (NES, 1988; content id of the European release). $1FF: screen
// (81 title / name entry / VS, 84 players menu, 87 wrestler select). $100 is 0
// until the players menu is left. Players menu: $12C counts 0-11, players-1
// times two plus 1 for TOURNAMENT; SELECT steps it round. Name entry: $70 is
// the column times three, $71 the row.

#define WM_PLAYERS(n) {92, 135 + 8 * (n - 1), 104, 142 + 8 * (n - 1), 2 * (n - 1), -1, 0, 0xFE}
static const tm_item wm_players[] = {
    WM_PLAYERS(1), WM_PLAYERS(2), WM_PLAYERS(3), WM_PLAYERS(4), WM_PLAYERS(5), WM_PLAYERS(6),
    {116, 150, 204, 158, 0, -1, 0, 0x01},   // STANDARD
    {116, 159, 204, 167, 1, -1, 0, 0x01},   // TOURNAMENT
    PRESS(0, 196, 255, 223, NES_START),     // PRESS START
    PRESS(20, 40, 236, 100, NES_START),     // the logo
};
#define WM_KEY(c, r) {31 + 24 * c, 99 + 16 * r, 55 + 24 * c, 114 + 16 * r, 3 * c, r, 0}
#define WM_ROW(r) WM_KEY(0, r), WM_KEY(1, r), WM_KEY(2, r), WM_KEY(3, r), WM_KEY(4, r), WM_KEY(5, r), WM_KEY(6, r), WM_KEY(7, r)
static const tm_item wm_name[] = { WM_ROW(0), WM_ROW(1), WM_ROW(2), WM_ROW(3) };
static const tm_item wm_wrestler[] = {
    PRESS(0, 76, 70, 112, NES_DOWN),        // the arrow: next wrestler
    PRESS(74, 60, 255, 124, NES_A),         // the wrestler: pick
};
static const tm_menu wrestlemania[] = {
    {.name = "title", .when = {{0x1FF, 0xFF, 0x81, 0}, {0x100, 0xFF, 0x00, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = NES_START},
    {.name = "players", WHEN1(0x1FF, 0x84), .cursor = 0x12C, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = NES_SELECT, .next = NES_SELECT, ITEMS(wm_players)},
    {.name = "name", .when = {{0x1FF, 0xFF, 0x81, 0}, {0x100, 0xFF, 0x01, 0}, {0x17, 0xFF, 0xB0, 1}}, .nwhen = 3,
     .cursor = 0x70, .mask = 0xFF, .cursor2 = 0x71, .mask2 = 0xFF, .prev = NES_LEFT, .next = NES_RIGHT,
     .prev2 = NES_UP, .next2 = NES_DOWN, .confirm = NES_A, ITEMS(wm_name)},
    {.name = "wrestler", WHEN1(0x1FF, 0x87), NO_CURSOR, ITEMS(wm_wrestler)},
};

// ---------------------------------------------------------------------------
// SEGA Pro Wrestling (Master System, 1986). $C005: 03 from the team select on,
// $C040 41 while picking (the 1UP pick, then the CPU's). $C042: the cursor,
// bit 0 the column and bit 1 the row. The game reads the pad every 16 frames.

#define SMS_UP 0x01
#define SMS_DOWN 0x02
#define SMS_LEFT 0x04
#define SMS_RIGHT 0x08
#define SMS_B1 0x10
#define SMS_B2 0x20
static const tm_item spw_teams[] = {
    {36, 50, 116, 112, 0, 0, 0, 0}, {140, 50, 220, 112, 1, 0, 0, 0},
    {36, 116, 116, 182, 0, 2, 0, 0}, {140, 116, 220, 182, 1, 2, 0, 0},
};
static const tm_menu spw[] = {
    {.name = "title", WHEN1(0xC005, 0xC1), NO_CURSOR, .anywhere = SMS_B1, .hold = 18},
    {.name = "teams", .when = {{0xC005, 0xFF, 0x03, 0}, {0xC040, 0xFF, 0x41, 0}}, .nwhen = 2,
     .cursor = 0xC042, .mask = 0x01, .cursor2 = 0xC042, .mask2 = 0x02, .prev = SMS_LEFT, .next = SMS_RIGHT,
     .prev2 = SMS_UP, .next2 = SMS_DOWN, .confirm = SMS_B1, ITEMS(spw_teams), .hold = 18},
};

// ---------------------------------------------------------------------------
// Title Match Pro Wrestling (7800, 1987). $2057 is 2 on the title, $2084 FF on
// the wrestler screen. There SELECT changes the kind of match, $20EC is the
// column and $20ED the row of the cursor, and button 1 picks.

#define A78_UP 0x01
#define A78_DOWN 0x02
#define A78_LEFT 0x04
#define A78_RIGHT 0x08
#define A78_B1 0x10
#define A78_SELECT 0x40
static const tm_item tmatch_pick[] = {
    {44, 34, 138, 116, 0, 0, 0, 0}, {176, 34, 270, 116, 1, 0, 0, 0},
    {44, 116, 138, 196, 0, 1, 0, 0}, {176, 116, 270, 196, 1, 1, 0, 0},
    PRESS(60, 10, 260, 28, A78_SELECT),    // the kind of match
};
static const tm_menu tmatch[] = {
    {.name = "title", WHEN1(0x2057, 0x02), NO_CURSOR, .anywhere = A78_SELECT, .hold = 6},
    {.name = "wrestlers", WHEN1(0x2084, 0xFF), .cursor = 0x20EC, .mask = 0xFF, .cursor2 = 0x20ED, .mask2 = 0xFF,
     .prev = A78_LEFT, .next = A78_RIGHT, .prev2 = A78_UP, .next2 = A78_DOWN, .confirm = A78_B1,
     ITEMS(tmatch_pick), .hold = 6},
};

// ---------------------------------------------------------------------------
// WWF Superstars (arcade, 1989). $1C0040: 03 attract, 04 wrestler select.
// $1C0017 counts credits. On the select screen $1C006D is the 1P cursor,
// 0-5 across two rows of three; $1C006C is 81 while 1P is still choosing.

#define WWF_UP 0x001
#define WWF_DOWN 0x002
#define WWF_LEFT 0x004
#define WWF_RIGHT 0x008
#define WWF_B1 0x010
#define WWF_START_A 0x040
#define WWF_COIN 0x200
#define WWF_FACE(c, r) {12 + 82 * c, 22 + 112 * r, 84 + 82 * c, 106 + 112 * r, c, r, 0, 0}
static const tm_item wwf_faces[] = {
    WWF_FACE(0, 0), WWF_FACE(1, 0), WWF_FACE(2, 0), WWF_FACE(0, 1), WWF_FACE(1, 1), WWF_FACE(2, 1),
};
static const tm_menu wwfsstar[] = {
    {.name = "insert coin", .when = {{0x1C0040, 0xFF, 0x03, 0}, {0x1C0017, 0xFF, 0x00, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = WWF_COIN, .hold = 6},
    {.name = "start", .when = {{0x1C0040, 0xFF, 0x03, 0}, {0x1C0017, 0xFF, 0x00, 1}}, .nwhen = 2, NO_CURSOR,
     .anywhere = WWF_START_A, .hold = 6},
    {.name = "wrestlers", .when = {{0x1C0040, 0xFF, 0x04, 0}, {0x1C006C, 0xFF, 0x81, 0}}, .nwhen = 2,
     .cursor = 0x1C006D, .mask = 0xFF, .cols = 3, .cursor2 = TM_NONE, .prev = WWF_LEFT, .next = WWF_RIGHT,
     .prev2 = WWF_UP, .next2 = WWF_DOWN, .confirm = WWF_B1, ITEMS(wwf_faces), .hold = 4},
};

// ---------------------------------------------------------------------------
// Fire Pro Wrestling Combination Tag (PC Engine, 1989). Title: $105D is 7,
// $402 the cursor. Player select: $C10 is 9 and $105D 0, $403 the cursor.
// Wrestler select (found by the call stack: $1D7 is 1F or EA only there): eight teams of
// two side by side, two teams on screen; $BD is team * 2 + row, $15 the team
// on the left. A pick is ignored while the newly lit face fades in.

#define PCE_UP 0x01
#define PCE_RIGHT 0x02
#define PCE_DOWN 0x04
#define PCE_LEFT 0x08
#define PCE_I 0x10
#define PCE_RUN 0x80
static const tm_item fpct_modes[] = {
    PICK(60, 153, 200, 166, 0),              // SINGLE MATCH
    PICK(60, 169, 200, 182, 1),              // TAG MATCH
    PICK(60, 186, 220, 206, 2),              // 5 VS 5 ELIMINATION MATCH
};
static const tm_item fpct_players[] = {
    PICK(60, 90, 210, 112, 0),               // 1P VS COM
    PICK(60, 122, 210, 144, 1),              // 1P VS 2P
};
#define FPCT_FACE(side, row) {16 + 128 * side, 44 + 89 * row, 112 + 128 * side, 126 + 89 * row, row, side, 0, 0}
static const tm_item fpct_faces[] = { FPCT_FACE(0, 0), FPCT_FACE(1, 0), FPCT_FACE(0, 1), FPCT_FACE(1, 1) };
static const tm_menu fpct[] = {
    {.name = "title", WHEN1(0x105D, 0x07), .cursor = 0x402, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = PCE_UP, .next = PCE_DOWN, .confirm = PCE_RUN, ITEMS(fpct_modes), .anywhere = PCE_RUN, .hold = 4},
    {.name = "players", .when = {{0xC10, 0xFF, 0x09, 0}, {0x105D, 0xFF, 0x00, 0}, {0x402, 0xFF, 0x00, 0}}, .nwhen = 3,
     .cursor = 0x403, .mask = 0xFF, .cursor2 = TM_NONE, .prev = PCE_UP, .next = PCE_DOWN, .confirm = PCE_RUN,
     ITEMS(fpct_players), .hold = 4},
    // The tag and 5 vs 5 player menus list multitap modes; one pad stays on 1P VS COM.
    {.name = "players (tag)", .when = {{0xC10, 0xFF, 0x09, 0}, {0x105D, 0xFF, 0x00, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = PCE_RUN, .hold = 4},
#define FPCT_WRESTLERS(stack) \
    {.name = "wrestlers", .when = {{0x1D7, 0xFF, stack, 0}, {0xC10, 0xFF, 0x09, 1}}, .nwhen = 2, \
     .cursor = 0xBD, .mask = 0xFF, .cols = 2, .cursor2 = TM_NONE, .scroll = 0x15, .scroll_wrap = 8, \
     .prev = PCE_UP, .next = PCE_DOWN, .prev2 = PCE_LEFT, .next2 = PCE_RIGHT, .confirm = PCE_I, \
     ITEMS(fpct_faces), .hold = 4, .settle = 50}
    FPCT_WRESTLERS(0x1F), FPCT_WRESTLERS(0xEA),
};

// ---------------------------------------------------------------------------
// Sgt. Slaughter's Mat Wars (C64, 1989). The managers screen is the one with
// only sprite 0 (the pointer) on; $9397 holds its x / 2 and $9398 its y.

#define C64_UP 0x01
#define C64_DOWN 0x02
#define C64_LEFT 0x04
#define C64_RIGHT 0x08
#define C64_FIRE 0x10
static const tm_menu matwars[] = {
    {.name = "managers", WHEN1(0x1D015, 0x01), .cursor = 0x9397, .cursor2 = 0x9398, .pointer = 1,
     .ptr_xshift = 1, .ptr_x0 = 10, .ptr_y0 = -12, .prev = C64_LEFT, .next = C64_RIGHT, .prev2 = C64_UP,
     .next2 = C64_DOWN, .confirm = C64_FIRE, .hold = 4},
};

// ---------------------------------------------------------------------------
// Superstar Pro Wrestling (Famicom, 1989). $1FD holds the screen: C8 title,
// C9 mode, CA password question (with $1FC 1A; 65 is the password grid,
// left to the pad), CC wrestler select, 82 finisher select
// (with $1FE 6B). $120 is the cursor of the first two menus (the password
// question counts 0 and 2), $122 of the last two.

static const tm_item ssp_modes[] = {
    PICK(24, 70, 244, 88, 0),               // 1P VS CP single
    PICK(24, 102, 244, 120, 1),             // 1P VS CP tag
    PICK(24, 166, 244, 184, 2),             // 1P VS 2P single
    PICK(24, 198, 244, 216, 3),             // 1P VS 2P tag
};
static const tm_item ssp_password[] = {
    PICK(120, 84, 240, 102, 0),             // don't enter one
    PICK(120, 116, 240, 134, 2),            // enter one
};
#define SSP_NAME(c, r) PICK(14 + 128 * (c), 36 + 32 * (r), 114 + 128 * (c), 58 + 32 * (r), 6 * (c) + (r))
static const tm_item ssp_wrestlers[] = {
    SSP_NAME(0, 0), SSP_NAME(0, 1), SSP_NAME(0, 2), SSP_NAME(0, 3), SSP_NAME(0, 4), SSP_NAME(0, 5),
    SSP_NAME(1, 0), SSP_NAME(1, 1), SSP_NAME(1, 2), SSP_NAME(1, 3), SSP_NAME(1, 4), SSP_NAME(1, 5),
};
#define SSP_MOVE(r) PICK(20, 56 + 16 * (r), 240, 70 + 16 * (r), r)
static const tm_item ssp_moves[] = {
    SSP_MOVE(0), SSP_MOVE(1), SSP_MOVE(2), SSP_MOVE(3), SSP_MOVE(4), SSP_MOVE(5), SSP_MOVE(6), SSP_MOVE(7),
};
static const tm_menu superstar[] = {
    {.name = "title", WHEN1(0x1FD, 0xC8), NO_CURSOR, .anywhere = NES_START},
    {.name = "mode", WHEN1(0x1FD, 0xC9), .cursor = 0x120, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = NES_UP, .next = NES_DOWN, .confirm = NES_START, ITEMS(ssp_modes)},
    {.name = "password", .when = {{0x1FD, 0xFF, 0xCA, 0}, {0x1FC, 0xFF, 0x1A, 0}}, .nwhen = 2, .cursor = 0x120, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = NES_UP, .next = NES_DOWN, .confirm = NES_START, ITEMS(ssp_password)},
    {.name = "wrestlers", WHEN1(0x1FD, 0xCC), .cursor = 0x122, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = NES_UP, .next = NES_DOWN, .confirm = NES_A, ITEMS(ssp_wrestlers)},
    {.name = "finishers", .when = {{0x1FD, 0xFF, 0x82, 0}, {0x1FE, 0xFF, 0x6B, 0}}, .nwhen = 2,
     .cursor = 0x122, .mask = 0xFF, .cursor2 = TM_NONE, .prev = NES_UP, .next = NES_DOWN, .confirm = NES_A,
     ITEMS(ssp_moves)},
};

// ---------------------------------------------------------------------------
// WCW World Championship Wrestling (NES, 1989), from the makers of Superstar
// Pro Wrestling and built the same way; its screens are $1FD/$1FE pairs: CA 5F
// title, CA 62 mode, CB 62 password question (YES 2 on the left, NO 0),
// CD 65 wrestler choice, 82 6B finisher select.

static const tm_item wcw_password[] = {
    PICK(44, 116, 116, 134, 2),             // YES
    PICK(132, 116, 204, 134, 0),            // NO
};
static const tm_menu wcw[] = {
    {.name = "title", .when = {{0x1FD, 0xFF, 0xCA, 0}, {0x1FE, 0xFF, 0x5F, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = NES_START},
    {.name = "mode", .when = {{0x1FD, 0xFF, 0xCA, 0}, {0x1FE, 0xFF, 0x62, 0}}, .nwhen = 2, .cursor = 0x120,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = NES_UP, .next = NES_DOWN, .confirm = NES_START, ITEMS(ssp_modes)},
    {.name = "password", .when = {{0x1FD, 0xFF, 0xCB, 0}, {0x1FE, 0xFF, 0x62, 0}}, .nwhen = 2, .cursor = 0x120,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = NES_RIGHT, .next = NES_LEFT, .confirm = NES_START,
     ITEMS(wcw_password)},
    {.name = "wrestlers", .when = {{0x1FD, 0xFF, 0xCD, 0}, {0x1FE, 0xFF, 0x65, 0}}, .nwhen = 2, .cursor = 0x122,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = NES_UP, .next = NES_DOWN, .confirm = NES_A, ITEMS(ssp_wrestlers)},
    {.name = "finishers", .when = {{0x1FD, 0xFF, 0x82, 0}, {0x1FE, 0xFF, 0x6B, 0}}, .nwhen = 2,
     .cursor = 0x122, .mask = 0xFF, .cursor2 = TM_NONE, .prev = NES_UP, .next = NES_DOWN, .confirm = NES_A,
     ITEMS(ssp_moves)},
};

// ---------------------------------------------------------------------------
// WWF WrestleMania Challenge (NES, 1990; content id of the European release).
// Screens by the call stack $1FC/$1FD: CC FD title, xB F3 game type (cursor
// $3BE), EE F5 captain, 41 FA wrestlers per team (cursor $3C0), E1 F4
// team-mate. Captain and team-mate cycle with LEFT/RIGHT and pick with A.

static const tm_item wmc_types[] = {
    PICK(48, 112, 96, 160, 0), PICK(104, 112, 152, 160, 1), PICK(160, 112, 208, 160, 2),
};
static const tm_item wmc_captain[] = {
    PRESS(0, 112, 96, 200, NES_LEFT),
    PRESS(96, 120, 160, 200, NES_A),         // the face and name: pick
    PRESS(160, 112, 255, 200, NES_RIGHT),
};
static const tm_item wmc_mate[] = {
    PRESS(0, 112, 96, 200, NES_LEFT),
    PRESS(140, 120, 210, 200, NES_A),        // the team-mate's face and name: pick
    PRESS(210, 112, 255, 200, NES_RIGHT),
};
static const tm_menu wmc[] = {
    {.name = "title", .when = {{0x1FC, 0xFF, 0xCC, 0}, {0x1FD, 0xFF, 0xFD, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = NES_START},
    {.name = "game type", .when = {{0x1FC, 0x0F, 0x0B, 0}, {0x1FD, 0xFF, 0xF3, 0}}, .nwhen = 2,
     .cursor = 0x3BE, .mask = 0xFF, .cursor2 = TM_NONE, .prev = NES_LEFT, .next = NES_RIGHT, .confirm = NES_A,
     ITEMS(wmc_types)},
    {.name = "captain", .when = {{0x1FC, 0xFF, 0xEE, 0}, {0x1FD, 0xFF, 0xF5, 0}}, .nwhen = 2, NO_CURSOR,
     ITEMS(wmc_captain)},
    {.name = "team size", .when = {{0x1FC, 0xFF, 0x41, 0}, {0x1FD, 0xFF, 0xFA, 0}}, .nwhen = 2,
     .cursor = 0x3C0, .mask = 0xFF, .cursor2 = TM_NONE, .prev = NES_LEFT, .next = NES_RIGHT, .confirm = NES_A,
     ITEMS(wmc_types)},
    {.name = "team-mate", .when = {{0x1FC, 0xFF, 0xE1, 0}, {0x1FD, 0xFF, 0xF4, 0}}, .nwhen = 2, NO_CURSOR,
     ITEMS(wmc_mate)},
};

// ---------------------------------------------------------------------------
// Cutie Suzuki no Ringside Angel (Mega Drive, 1990). $FF8862 is the screen:
// 0A title, 06 mode select (cursor $FFE764), 00 wrestler select, 0E the
// match card. The wrestler select is a ring of faces with the middle one
// chosen: RIGHT brings the left face to the middle, A picks, A again confirms.

#define MD_UP 0x01
#define MD_DOWN 0x02
#define MD_LEFT 0x04
#define MD_RIGHT 0x08
#define MD_B 0x10
#define MD_C 0x20
#define MD_A 0x40
#define MD_START 0x80
static const tm_item cutie_modes[] = {
    PICK(200, 117, 310, 132, 0),            // 1PLAYER
    PICK(200, 133, 310, 148, 1),            // 2PLAYER
    PICK(200, 149, 310, 164, 2),            // BATTLES
    PICK(200, 165, 310, 180, 3),            // WATCH
};
static const tm_item cutie_faces[] = {
    PRESS(52, 20, 124, 90, MD_RIGHT),       // the face on the left
    PRESS(124, 20, 196, 90, MD_A),          // the middle face: pick
    PRESS(196, 20, 268, 90, MD_LEFT),       // the face on the right
    PRESS(120, 140, 200, 210, MD_A),        // the 1P box: pick / confirm
};
static const tm_menu cutie[] = {
    {.name = "title", WHEN1(0xFF8862, 0x0A), NO_CURSOR, .anywhere = MD_START, .hold = 4},
    {.name = "mode", WHEN1(0xFF8862, 0x06), .cursor = 0xFFE764, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = MD_UP, .next = MD_DOWN, .confirm = MD_START, ITEMS(cutie_modes), .hold = 4, .settle = 20},
    {.name = "wrestlers", WHEN1(0xFF8862, 0x00), NO_CURSOR, ITEMS(cutie_faces), .hold = 4},
    {.name = "match card", WHEN1(0xFF8862, 0x0E), NO_CURSOR, .anywhere = MD_START, .hold = 4},
};

// ---------------------------------------------------------------------------
// Thunder Pro Wrestling Retsuden (Mega Drive, 1992). $FF1103 is the screen:
// 02 "push start", 03 START / OPTION, 06 mode select, 08 player select, 0B
// wrestler select (C picks), 11 the round card. $FF110B is the cursor on the
// menus. The wrestler grid shows two of its four columns: $FF1109 is the
// column, $FF1108 the row, $FF111C the page. EXCITING then sets the rules
// (screen 0D), one row at a time ($FF111D): time limit, falls, lumberjack
// match, no rope breaks; each row is picked with C.

static const tm_item tpw_title[] = {
    PICK(100, 155, 230, 170, 0),            // START
    PICK(100, 171, 230, 186, 1),            // OPTION
};
static const tm_item tpw_modes[] = {
    PICK(60, 71, 300, 86, 0),               // WORLD CHAMPIONSHIP
    PICK(60, 95, 300, 110, 1),              // EXCITING
    PICK(60, 119, 300, 134, 2),             // ELIMINATION
    PICK(60, 143, 300, 158, 3),             // HANDICAP
};
static const tm_item tpw_players[] = {
    PICK(120, 64, 260, 79, 0),              // single: 1P VS COM
    PICK(120, 88, 260, 103, 1),             //         1P VS 2P
    PICK(120, 112, 260, 127, 2),            // tag:    1P VS COM
    PICK(120, 136, 260, 151, 3),            //         1P VS 2P
    PICK(120, 160, 260, 175, 4),            // 1P&2P VS COM
};
static const tm_item tpw_faces[] = {
    {30, 46, 140, 130, 0, 0},  {170, 46, 280, 130, 1, 0},
    {30, 134, 140, 218, 0, 1}, {170, 134, 280, 218, 1, 1},
    PRESS(0, 46, 26, 218, MD_LEFT),         // the screen edges turn the page
    PRESS(294, 46, 320, 218, MD_RIGHT),
};
static const tm_item tpw_time[] = {
    {50, 62, 98, 81, 0, 0},   {106, 62, 158, 81, 1, 0},  {166, 62, 218, 81, 2, 0},  {226, 62, 296, 81, 3, 0},
    {50, 86, 98, 105, 0, 1},  {106, 86, 158, 105, 1, 1}, {166, 86, 218, 105, 2, 1}, {226, 86, 296, 105, 3, 1},
};
static const tm_item tpw_falls[] = {
    PICK(66, 118, 128, 137, 0),             // one fall
    PICK(136, 118, 198, 137, 1),            // two out of three
};
static const tm_item tpw_lumberjack[] = {
    PICK(206, 150, 245, 169, 1),            // YES
    PICK(246, 150, 288, 169, 0),            // NO
};
static const tm_item tpw_ropes[] = {
    PICK(206, 174, 245, 193, 1),
    PICK(246, 174, 288, 193, 0),
};
#define TPW_RULE(n, row, list) \
    {.name = n, .when = {{0xFF1103, 0xFF, 0x0D}, {0xFF111D, 0xFF, row}}, .nwhen = 2, .cursor = 0xFF110B, \
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = MD_LEFT, .next = MD_RIGHT, .confirm = MD_C, ITEMS(list), .hold = 8}
static const tm_menu tpw[] = {
    {.name = "push start", WHEN1(0xFF1103, 0x02), NO_CURSOR, .anywhere = MD_START, .hold = 4},
    {.name = "title", WHEN1(0xFF1103, 0x03), .cursor = 0xFF110B, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = MD_UP, .next = MD_DOWN, .confirm = MD_START, ITEMS(tpw_title), .hold = 4},
    {.name = "mode", WHEN1(0xFF1103, 0x06), .cursor = 0xFF110B, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = MD_UP, .next = MD_DOWN, .confirm = MD_START, ITEMS(tpw_modes), .hold = 4},
    {.name = "players", WHEN1(0xFF1103, 0x08), .cursor = 0xFF110B, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = MD_UP, .next = MD_DOWN, .confirm = MD_START, ITEMS(tpw_players), .hold = 4},
    {.name = "wrestlers", WHEN1(0xFF1103, 0x0B), .cursor = 0xFF1109, .mask = 0xFF,
     .cursor2 = 0xFF1108, .mask2 = 0xFF, .scroll = 0xFF111C, .scroll_cols = 1, .scroll_shift = -1,
     .prev = MD_LEFT, .next = MD_RIGHT, .prev2 = MD_UP, .next2 = MD_DOWN,
     .confirm = MD_C, ITEMS(tpw_faces), .hold = 8, .settle = 20},
    {.name = "time limit", .when = {{0xFF1103, 0xFF, 0x0D}, {0xFF111D, 0xFF, 0}}, .nwhen = 2,
     .cursor = 0xFF110B, .mask = 0xFF, .cursor2 = TM_NONE, .cols = 4, .prev = MD_LEFT, .next = MD_RIGHT,
     .prev2 = MD_UP, .next2 = MD_DOWN, .confirm = MD_C, ITEMS(tpw_time), .hold = 8},
    TPW_RULE("falls", 1, tpw_falls),
    TPW_RULE("lumberjack", 2, tpw_lumberjack),
    TPW_RULE("rope breaks", 3, tpw_ropes),
    {.name = "round card", WHEN1(0xFF1103, 0x11), NO_CURSOR, .anywhere = MD_START, .hold = 8},
};

// ---------------------------------------------------------------------------
// HAL Wrestling (Game Boy, 1990). The call stack tells the screens apart:
// $DFFD/$DFFE are 02 0D on the title, 04 21 mode select, 05 24 wrestler
// select, 10 2A the introduction. Title: $C2DB is 1 on 1 PLAYER, 0 on
// 2 PLAYERS. Mode: $C2DC. Wrestlers: two panels, $C299 40 / 80 for the
// top / bottom one.

#define GB_RIGHT 0x01
#define GB_LEFT 0x02
#define GB_UP 0x04
#define GB_DOWN 0x08
#define GB_A 0x10
#define GB_B 0x20
#define GB_START 0x80
#define HAL_SCREEN(a, b) .when = {{0xDFFD, 0xFF, a, 0}, {0xDFFE, 0xFF, b, 0}}, .nwhen = 2
static const tm_item hal_players[] = {
    PICK(10, 64, 80, 86, 1),                // 1 PLAYER
    PICK(80, 64, 152, 86, 0),               // 2 PLAYERS
};
static const tm_item hal_modes[] = {
    PICK(8, 40, 152, 74, 0),                // SINGLE MATCH
    PICK(8, 80, 152, 128, 1),               // 4 VS 4 ELIMINATION MATCH
};
static const tm_item hal_wrestlers[] = {
    PICK(4, 20, 156, 80, 0x40),             // the top wrestler
    PICK(4, 82, 156, 142, 0x80),            // the bottom one
};
static const tm_menu hal[] = {
    {.name = "title", HAL_SCREEN(0x02, 0x0D), .cursor = 0xC2DB, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = GB_RIGHT, .next = GB_LEFT, .confirm = GB_START, ITEMS(hal_players), .anywhere = GB_START, .hold = 4},
    {.name = "mode", HAL_SCREEN(0x04, 0x21), .cursor = 0xC2DC, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = GB_UP, .next = GB_DOWN, .confirm = GB_A, ITEMS(hal_modes), .hold = 4},
    {.name = "wrestlers", HAL_SCREEN(0x05, 0x24), .cursor = 0xC299, .mask = 0xC0, .cursor2 = TM_NONE,
     .prev = GB_UP, .next = GB_DOWN, .confirm = GB_A, ITEMS(hal_wrestlers), .hold = 4},
    {.name = "introduction", HAL_SCREEN(0x10, 0x2A), NO_CURSOR, .anywhere = GB_A, .hold = 4},
};

// ---------------------------------------------------------------------------
// Fire Pro Wrestling 2nd Bout (PC Engine, 1991). $3B3 is the screen: 01 title
// (cursor $3C9), 03 single / tag (cursor $3C9), 04 players (one pad: stays on
// 1P VS COM), 07 wrestler select, 0B match rules. The wrestler grid works as
// in Combination Tag: $BC is team * 2 + row, $15 the team on the left, eight
// teams. The same grid then picks the opponent ($B4 goes from 0 to 1),
// with its cursor in $BD. The rules screen goes on with I, 08 the match card
// with RUN.

static const tm_item fp2_modes[] = {
    PICK(40, 121, 240, 135, 0),             // EXCITE SERIES
    PICK(40, 137, 240, 151, 1),             // WORLD CHAMPION SERIES
    PICK(40, 153, 240, 167, 2),             // SUPER TOURNAMENT
    PICK(40, 169, 240, 183, 3),             // ELIMINATION MATCH
};
static const tm_menu fp2[] = {
    {.name = "title", WHEN1(0x3B3, 0x01), .cursor = 0x3C9, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = PCE_UP, .next = PCE_DOWN, .confirm = PCE_RUN, ITEMS(fp2_modes), .anywhere = PCE_RUN, .hold = 4},
    {.name = "match type", WHEN1(0x3B3, 0x03), .cursor = 0x3C9, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = PCE_UP, .next = PCE_DOWN, .confirm = PCE_RUN, ITEMS(fpct_players), .hold = 4},
    {.name = "players", WHEN1(0x3B3, 0x04), NO_CURSOR, .anywhere = PCE_RUN, .hold = 4},
#define FP2_PICK(who, flag, cur, nudge) \
    {.name = who, .when = {{0x3B3, 0xFF, 0x07, 0}, {0xB4, 0xFF, flag, 0}}, .nwhen = 2, .cursor = cur, .mask = 0xFF, \
     .cols = 2, .cursor2 = TM_NONE, .scroll = 0x15, .scroll_wrap = 8, .prev = PCE_UP, .next = PCE_DOWN, \
     .prev2 = PCE_LEFT, .next2 = PCE_RIGHT, .confirm = PCE_I, ITEMS(fpct_faces), .hold = 4, .settle = 50, .prime = nudge}
    FP2_PICK("your wrestler", 0, 0xBC, 0),
    FP2_PICK("opponent", 1, 0xBD, PCE_RIGHT),  // $BD is only set once the opponent's cursor has moved
    {.name = "rules", WHEN1(0x3B3, 0x0B), NO_CURSOR, .anywhere = PCE_I, .hold = 4},  // one tap per setting
    {.name = "match card", WHEN1(0x3B3, 0x08), NO_CURSOR, .anywhere = PCE_RUN, .hold = 4},
};

// ---------------------------------------------------------------------------
// WWF WrestleFest (arcade, 1991). $1C1705: 00 attract, 30 with credits, 60 game
// and player select ($1C0598 00 / FF tells them apart), 08 in the ring. Game
// select: $1C0161 is 1 on Royal Rumble, 0 on Saturday Night's Main Event.
// Player select: five columns of wrestlers in two rows, three on screen;
// $1C05D3 is row * 5 + column and $1C015E the column on the left.

#define WF_UP 0x001
#define WF_DOWN 0x002
#define WF_LEFT 0x004
#define WF_RIGHT 0x008
#define WF_B1 0x010
#define WF_START 0x040
#define WF_COIN 0x200
static const tm_item wf_games[] = {
    PICK(10, 50, 150, 220, 1),              // Royal Rumble
    PICK(170, 50, 310, 220, 0),             // Saturday Night's Main Event
};
#define WF_FACE(c, r) {28 + 96 * c, 36 + 97 * r, 118 + 96 * c, 128 + 97 * r, c, r, 0, 0}
static const tm_item wf_faces[] = {
    WF_FACE(0, 0), WF_FACE(1, 0), WF_FACE(2, 0), WF_FACE(0, 1), WF_FACE(1, 1), WF_FACE(2, 1),
};
static const tm_menu wwfwfest[] = {
    {.name = "insert coin", WHEN1(0x1C1705, 0x00), NO_CURSOR, .anywhere = WF_COIN, .hold = 6},
    {.name = "start", WHEN1(0x1C1705, 0x30), NO_CURSOR, .anywhere = WF_START, .hold = 6},
    {.name = "game", .when = {{0x1C1705, 0xFF, 0x60, 0}, {0x1C0598, 0xFF, 0x00, 0}}, .nwhen = 2,
     .cursor = 0x1C0161, .mask = 0xFF, .cursor2 = TM_NONE, .prev = WF_RIGHT, .next = WF_LEFT, .confirm = WF_B1,
     ITEMS(wf_games), .hold = 4},
    {.name = "wrestlers", .when = {{0x1C1705, 0xFF, 0x60, 0}, {0x1C0598, 0xFF, 0xFF, 0}}, .nwhen = 2,
     .cursor = 0x1C05D3, .mask = 0xFF, .cols = 5, .cursor2 = TM_NONE, .scroll = 0x1C015E, .scroll_cols = 1,
     .prev = WF_LEFT, .next = WF_RIGHT, .prev2 = WF_UP, .next2 = WF_DOWN, .confirm = WF_B1, ITEMS(wf_faces),
     .hold = 4, .settle = 10},
};

// ---------------------------------------------------------------------------
// WWF Superstars (Game Boy, 1991). $D473 is the screen: 01 title, 02 the
// wrestler and falls choices and the match card ($D470 C1 while choosing the
// wrestler, C3 after; $D479 holds the falls once chosen, 0 before), 03 the time limit
// (and the match: $D4D0 is 03 only on the time limit). The
// wrestler screen shows one face at a time: A the next, B the one before,
// START takes it. Falls cursor $D471, time cursor $D563.
static const tm_item wss_wrestler[] = {
    PRESS(0, 0, 52, 144, GB_B),            // left: the one before
    PRESS(108, 0, 160, 144, GB_A),         // right: the next
    PRESS(52, 0, 108, 144, GB_START),      // the face and name: take him
};
static const tm_item wss_falls[] = {PICK(16, 92, 144, 108, 0), PICK(16, 108, 144, 124, 1)};
static const tm_item wss_time[] = {PICK(16, 76, 144, 92, 0), PICK(16, 92, 144, 108, 1), PICK(16, 108, 144, 124, 2)};
static const tm_menu wss[] = {
    {.name = "title", WHEN1(0xD473, 0x01), NO_CURSOR, .anywhere = GB_START, .hold = 4},
    {.name = "wrestler", .when = {{0xD473, 0xFF, 0x02, 0}, {0xD470, 0xFF, 0xC1, 0}}, .nwhen = 2, NO_CURSOR,
     ITEMS(wss_wrestler), .hold = 4},
    {.name = "falls", .when = {{0xD473, 0xFF, 0x02, 0}, {0xD470, 0xFF, 0xC3, 0}, {0xD479, 0xFF, 0x00, 0}}, .nwhen = 3,
     .cursor = 0xD471, .mask = 0xFF, .cursor2 = TM_NONE, .prev = GB_UP, .next = GB_DOWN, .confirm = GB_START,
     ITEMS(wss_falls), .hold = 4},
    {.name = "time limit", .when = {{0xD473, 0xFF, 0x03, 0}, {0xD4D0, 0xFF, 0x03, 0}}, .nwhen = 2, .cursor = 0xD563, .mask = 0xFF, .cursor2 = TM_NONE, .prev = GB_UP,
     .next = GB_DOWN, .confirm = GB_START, ITEMS(wss_time), .hold = 4},
    {.name = "match card", .when = {{0xD473, 0xFF, 0x02, 0}, {0xD470, 0xFF, 0xC3, 0}, {0xD479, 0xFF, 0x00, 1}}, .nwhen = 3,
     NO_CURSOR, .anywhere = GB_START, .hold = 4},
};

// ---------------------------------------------------------------------------
// Shin Nippon Pro Wrestling: Toukon Sanjushi (Game Boy, 1991). $C59F says
// which screen runs: 00 the New Japan logo (START), 69 title (1 PLAYER / OPTION), 79 character select, F6
// Choshu's speech, 0C the match card. $C382 is the cursor on both menus.
static const tm_item tks_title[] = {PICK(24, 92, 136, 108, 0), PICK(24, 108, 136, 124, 1)};
static const tm_item tks_chars[] = {PICK(8, 28, 56, 140, 0), PICK(56, 28, 104, 140, 1), PICK(104, 28, 152, 140, 2)};
static const tm_menu tks[] = {
    {.name = "logo", WHEN1(0xC59F, 0x00), NO_CURSOR, .anywhere = GB_START, .hold = 4},
    {.name = "title", WHEN1(0xC59F, 0x69), .cursor = 0xC382, .mask = 0xFF, .cursor2 = TM_NONE, .prev = GB_UP,
     .next = GB_DOWN, .confirm = GB_START, ITEMS(tks_title), .hold = 4},
    {.name = "characters", WHEN1(0xC59F, 0x79), .cursor = 0xC382, .mask = 0xFF, .cursor2 = TM_NONE, .prev = GB_LEFT,
     .next = GB_RIGHT, .confirm = GB_A, ITEMS(tks_chars), .hold = 4},
    {.name = "speech", WHEN1(0xC59F, 0xF6), NO_CURSOR, .anywhere = GB_A, .hold = 4},
    {.name = "match card", WHEN1(0xC59F, 0x0C), NO_CURSOR, .anywhere = GB_A, .hold = 4},
};

// ---------------------------------------------------------------------------
// WWF Superstars 2 (Game Boy, 1992). The menus are rows of two or three icons
// under the WWF logo; $FF9D is the cursor's X (30 / 60 for two icons, 20 / 48
// / 70 for three). $C28E FF with $C218 C9 marks a two-icon menu, 00 with 21
// a three-icon one (both 00 on the title), with the cursor sprite's Y ($C100)
// at 60; START picks. The wrestler grid (3 x 2, for you and the computer) has
// $C28E A0, the cursor at X $FF9D and Y $C100 (20 / 48), and A picks.
static const tm_item ws2_two[] = {PICK(28, 72, 80, 112, 0x30), PICK(80, 72, 132, 112, 0x60)};
static const tm_item ws2_three[] = {PICK(16, 72, 60, 112, 0x20), PICK(60, 72, 100, 112, 0x48), PICK(100, 72, 144, 112, 0x70)};
#define WS2_FACE(c, r) {20 + 40 * c, 14 + 40 * r, 60 + 40 * c, 54 + 40 * r, 0x20 + 0x28 * c, 0x20 + 0x28 * r, 0, 0}
static const tm_item ws2_faces[] = {WS2_FACE(0, 0), WS2_FACE(1, 0), WS2_FACE(2, 0), WS2_FACE(0, 1), WS2_FACE(1, 1), WS2_FACE(2, 1)};
static const tm_menu ws2[] = {
    {.name = "title", .when = {{0xC28E, 0xFF, 0x00, 0}, {0xC218, 0xFF, 0x00, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = GB_START, .hold = 4},
    {.name = "two icons", .when = {{0xC28E, 0xFF, 0xFF, 0}, {0xC218, 0xFF, 0xC9, 0}, {0xC100, 0xFF, 0x60, 0}}, .nwhen = 3,
     .cursor = 0xFF9D,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = GB_LEFT, .next = GB_RIGHT, .confirm = GB_START, ITEMS(ws2_two), .hold = 4,
     .settle = 10},
    {.name = "three icons", .when = {{0xC28E, 0xFF, 0x00, 0}, {0xC218, 0xFF, 0x00, 1}, {0xC100, 0xFF, 0x60, 0}},
     .nwhen = 3, .cursor = 0xFF9D,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = GB_LEFT, .next = GB_RIGHT, .confirm = GB_START, ITEMS(ws2_three),
     .hold = 4, .settle = 10},
    {.name = "wrestlers", WHEN1(0xC28E, 0xA0), .cursor = 0xFF9D, .mask = 0xFF, .cursor2 = 0xC100, .mask2 = 0xFF,
     .prev = GB_LEFT, .next = GB_RIGHT, .prev2 = GB_UP, .next2 = GB_DOWN, .confirm = GB_A, ITEMS(ws2_faces), .hold = 4},
};

// ---------------------------------------------------------------------------
// Appoooh (arcade, 1984). $E390 says where the game is: 00 attract, B1 waiting
// for START with credits in, B2 the wrestler select, B3 / B4 the introduction
// and the match. The select has eight wrestlers in two columns of four;
// $E272 counts down the columns (column * 4 + row) and button 1 picks.

#define APP_UP 0x001
#define APP_RIGHT 0x002
#define APP_DOWN 0x004
#define APP_LEFT 0x008
#define APP_B1 0x010
#define APP_COIN 0x080
#define APP_START1 0x100
#define APP_FACE(c, r) {6 + 72 * c, 20 + 40 * r, 76 + 72 * c, 60 + 40 * r, r, c, 0, 0}
static const tm_item app_faces[] = {
    APP_FACE(0, 0), APP_FACE(0, 1), APP_FACE(0, 2), APP_FACE(0, 3),
    APP_FACE(1, 0), APP_FACE(1, 1), APP_FACE(1, 2), APP_FACE(1, 3),
};
static const tm_menu appoooh[] = {
    {.name = "insert coin", WHEN1(0xE390, 0x00), NO_CURSOR, .anywhere = APP_COIN, .hold = 6},
    {.name = "start", WHEN1(0xE390, 0xB1), NO_CURSOR, .anywhere = APP_START1, .hold = 6},
    // the engine's rows are the columns here
    {.name = "wrestlers", WHEN1(0xE390, 0xB2), .cursor = 0xE272, .mask = 0xFF, .cols = 4, .cursor2 = TM_NONE,
     .prev = APP_UP, .next = APP_DOWN, .prev2 = APP_LEFT, .next2 = APP_RIGHT, .confirm = APP_B1, ITEMS(app_faces),
     .hold = 4},
};

// ---------------------------------------------------------------------------
// Super Fire Pro Wrestling (Super Famicom, 1991). The call stack tells the
// screens apart: $1FF7/$1FF8 30 B6 on the title; $1FF5/$1FF6 0C 9F mode
// select (cursor $0636), F2 9F single / tag ($0634), 29 A2 the time limit and
// falls, AD A2 lumberjack match yes / no (both keep the cursor's sprite
// position in $0496), EB A0 1P / 1P 2P vs COM (the cursor's sprite in $0498); $1FF7/$1FF8 A5 99
// options ($06A7). $1FFB/$1FFC 8C B8 is a wrestler select, $1FF9 A2 for one
// wrestler (a 5-wide grid, $0691 = row * 5 + column) and A3 for tag teams; $068D has bit 1
// clear for 1P's picks and set for 2P's (Exhibition), which are made on the
// second pad. 2F B9 the match card.

#define SN_R 0x0010
#define SN_L 0x0020
#define SN_X 0x0040
#define SN_A 0x0080
#define SN_RIGHT 0x0100
#define SN_LEFT 0x0200
#define SN_DOWN 0x0400
#define SN_UP 0x0800
#define SN_START 0x1000
#define SN_SELECT 0x2000
#define SN_Y 0x4000
#define SN_B 0x8000
#define SN_PAD2(k) ((uint32_t)(k) << 16)
#define SFP_STACK(a, x, y) .when = {{a, 0xFF, x, 0}, {a + 1, 0xFF, y, 0}}, .nwhen = 2
static const tm_item sfp_modes[] = {
    PICK(24, 36, 124, 60, 0),               // official league (against the computer)
    PICK(24, 60, 124, 84, 1),               // exhibition match
    PICK(24, 84, 124, 108, 2),              // elimination
    PICK(24, 108, 124, 132, 3),             // open league
    PICK(24, 132, 124, 156, 4),             // wrestling dojo
    PICK(24, 156, 124, 180, 5),             // PASSWORD
    PICK(24, 180, 124, 206, 6),             // OPTION
};
static const tm_item sfp_stag[] = {
    PICK(136, 138, 244, 164, 0),            // SINGLE
    PICK(136, 164, 244, 192, 1),            // TAG
};
static const tm_item sfp_players[] = {
    PICK(136, 138, 244, 164, 0x90),         // 1P vs COM
    PICK(136, 164, 244, 192, 0xA8),         // 1P 2P vs COM
};
static const tm_item sfp_time[] = {
    {134, 136, 164, 163, 0x8F, -1, SN_RIGHT},   // the minutes: next setting
    {158, 164, 192, 192, 0xA7, -1, SN_RIGHT},   // the falls: next setting
    PRESS(164, 136, 248, 163, SN_A),            // the words: go on
    PRESS(192, 164, 248, 192, SN_A),
    PRESS(128, 8, 248, 126, SN_A),              // the window above
};
static const tm_item sfp_yesno[] = {
    PICK(138, 166, 184, 198, 0x8F),         // YES
    PICK(184, 166, 228, 198, 0xB6),         // NO
};
#define SFP_FACE(c, r) {8 + 48 * c, 128 + 16 * r, 56 + 48 * c, 144 + 16 * r, c, r, 0, 0}
static const tm_item sfp_faces[] = {
    SFP_FACE(0, 0), SFP_FACE(1, 0), SFP_FACE(2, 0), SFP_FACE(3, 0), SFP_FACE(4, 0),
    SFP_FACE(0, 1), SFP_FACE(1, 1), SFP_FACE(2, 1), SFP_FACE(3, 1), SFP_FACE(4, 1),
    SFP_FACE(0, 2), SFP_FACE(1, 2), SFP_FACE(2, 2), SFP_FACE(3, 2), SFP_FACE(4, 2),
    SFP_FACE(0, 3), SFP_FACE(1, 3), SFP_FACE(2, 3), SFP_FACE(3, 3), SFP_FACE(4, 3),
    SFP_FACE(0, 4),
};
static const tm_item sfp_options[] = {
    {24, 36, 232, 60, 0, -1, SN_RIGHT},     // COM LEVEL
    {24, 60, 232, 84, 1, -1, SN_RIGHT},     // 1P CONTROL
    {24, 84, 232, 108, 2, -1, SN_RIGHT},    // 2P CONTROL
    {24, 108, 232, 132, 3, -1, SN_RIGHT},   // MUSIC TEST
    {24, 132, 232, 156, 4, -1, SN_RIGHT},   // SOUND VOLUME
    {24, 156, 232, 182, 5, -1, SN_RIGHT},   // MUSIC VOLUME
    {24, 186, 232, 212, 6, -1, SN_A},       // EXIT
};
// Tag teams: two columns of five, counted down the columns ($0691 = column * 5
// + row), so the engine's "rows" are the columns here.
#define SFP_TEAM(c, r) {8 + 120 * c, 128 + 16 * r, 128 + 120 * c, 144 + 16 * r, r, c, 0, 0}
static const tm_item sfp_teams[] = {
    SFP_TEAM(0, 0), SFP_TEAM(0, 1), SFP_TEAM(0, 2), SFP_TEAM(0, 3), SFP_TEAM(0, 4),
    SFP_TEAM(1, 0), SFP_TEAM(1, 1), SFP_TEAM(1, 2), SFP_TEAM(1, 3), SFP_TEAM(1, 4),  // the last is TAG EDIT
};
#define SFP_SELECT(top) {0x1FFB, 0xFF, 0x8C, 0}, {0x1FFC, 0xFF, 0xB8, 0}, {0x1FF9, 0xFF, top, 0}
#define SFP_FACES(who, flag, k) \
    {.name = who, .when = {SFP_SELECT(0xA2), {0x068D, 0x02, flag, 0}}, .nwhen = 4, \
     .cursor = 0x0691, .mask = 0xFF, .cols = 5, .cursor2 = TM_NONE, .prev = k(SN_LEFT), .next = k(SN_RIGHT), \
     .prev2 = k(SN_UP), .next2 = k(SN_DOWN), .confirm = k(SN_A), ITEMS(sfp_faces), .hold = 4, .settle = 24}
#define SFP_TEAMS(who, flag, k) \
    {.name = who, .when = {SFP_SELECT(0xA3), {0x068D, 0x02, flag, 0}}, .nwhen = 4, \
     .cursor = 0x0691, .mask = 0xFF, .cols = 5, .cursor2 = TM_NONE, .prev = k(SN_UP), .next = k(SN_DOWN), \
     .prev2 = k(SN_LEFT), .next2 = k(SN_RIGHT), .confirm = k(SN_A), ITEMS(sfp_teams), .hold = 4, .settle = 24}
#define SFP_PAD1(k) (k)
static const tm_menu sfp[] = {
    {.name = "title", SFP_STACK(0x1FF7, 0x30, 0xB6), NO_CURSOR, .anywhere = SN_START, .hold = 4},
    {.name = "mode", SFP_STACK(0x1FF5, 0x0C, 0x9F), .cursor = 0x0636, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_UP, .next = SN_DOWN, .confirm = SN_A, ITEMS(sfp_modes), .hold = 4},
    {.name = "single / tag", SFP_STACK(0x1FF5, 0xF2, 0x9F), .cursor = 0x0634, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_UP, .next = SN_DOWN, .confirm = SN_A, ITEMS(sfp_stag), .hold = 4},
    {.name = "players", SFP_STACK(0x1FF5, 0xEB, 0xA0), .cursor = 0x0498, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_UP, .next = SN_DOWN, .confirm = SN_A, ITEMS(sfp_players), .hold = 4},
    {.name = "time limit", SFP_STACK(0x1FF5, 0x29, 0xA2), .cursor = 0x0496, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_UP, .next = SN_DOWN, ITEMS(sfp_time), .anywhere = SN_A, .hold = 4},
    {.name = "lumberjack", SFP_STACK(0x1FF5, 0xAD, 0xA2), .cursor = 0x0496, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_LEFT, .next = SN_RIGHT, .confirm = SN_A, ITEMS(sfp_yesno), .hold = 4},
    {.name = "options", SFP_STACK(0x1FF7, 0xA5, 0x99), .cursor = 0x06A7, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_UP, .next = SN_DOWN, ITEMS(sfp_options), .hold = 4},
    SFP_FACES("1P wrestler", 0, SFP_PAD1),
    SFP_FACES("2P wrestler", 2, SN_PAD2),
    SFP_TEAMS("1P tag team", 0, SFP_PAD1),
    SFP_TEAMS("2P tag team", 2, SN_PAD2),
    {.name = "match card", SFP_STACK(0x1FFB, 0x2F, 0xB9), NO_CURSOR, .anywhere = SN_A, .hold = 4},
};

// ---------------------------------------------------------------------------
// WWF WrestleMania: Steel Cage Challenge (NES, 1992; content id of the European
// release). $0E is 3 on the title and 6 after it; $12 tells the rest apart:
// 85 the GAME SELECTION pages, 8C the wrestler select, 91 the ring
// announcer. Each page is a list of up to four lines (cursor $0424); which
// lines show depends on the earlier picks, but they always sit on the same
// rows. On the wrestler select RIGHT shows the next wrestler and A picks.

static const tm_item scc_lines[] = {
    PICK(20, 132, 236, 147, 0), PICK(20, 148, 236, 163, 1),
    PICK(20, 164, 236, 179, 2), PICK(20, 180, 236, 195, 3),
};
static const tm_item scc_wrestlers[] = {
    PRESS(16, 50, 96, 125, NES_A),          // your portrait: pick
    PRESS(96, 50, 250, 125, NES_RIGHT),     // the rest of your row: next wrestler
    PRESS(16, 130, 96, 200, NES_A),         // a partner / player two: pick
    PRESS(96, 130, 250, 200, NES_RIGHT),
};
static const tm_menu scc[] = {
    {.name = "title", WHEN1(0x0E, 3), NO_CURSOR, .anywhere = NES_START},
    {.name = "game selection", .when = {{0x0E, 0xFF, 6, 0}, {0x12, 0xFF, 0x85, 0}}, .nwhen = 2,
     .cursor = 0x0424, .mask = 0xFF, .cursor2 = TM_NONE, .prev = NES_UP, .next = NES_DOWN,
     .confirm = NES_START, ITEMS(scc_lines)},
    {.name = "wrestlers", .when = {{0x0E, 0xFF, 6, 0}, {0x12, 0xFF, 0x8C, 0}}, .nwhen = 2, NO_CURSOR,
     ITEMS(scc_wrestlers)},
    {.name = "announcer", .when = {{0x0E, 0xFF, 6, 0}, {0x12, 0xFF, 0x91, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = NES_A},
};

// ---------------------------------------------------------------------------
// Super Fire Pro Wrestling 2 (Super Famicom, 1992). B picks and A goes back.
// The call stack tells the screens apart: $1FF4/$1FF5 AD 9F (with $1FF8 54)
// the title, $1FF6/$1FF7 18 B6 the mode grid (cursor $039E = column * 3 +
// row), $1FF4/$1FF5 9E D2 single / tag ($03A0: 1 / 2; 9E 33 and a third line,
// handicap, for exhibitions), $1FF5/$1FF6 58 B1 the
// wrestler grid (5 wide, $03BC = row * 5 + column; 2B B2 in exhibitions), 80 DE
// the match card (80 69 in exhibitions). Exhibitions first set the rules (8A 19, row $0550): B
// changes the row's setting, START goes on.

static const tm_item sfp2_modes[] = {
    {24, 36, 140, 59, 0, 0},  {24, 60, 140, 83, 1, 0},  {24, 84, 140, 107, 2, 0},   // league, exhibition, elimination
    {140, 36, 236, 59, 0, 1}, {140, 60, 236, 83, 1, 1}, {140, 84, 236, 107, 2, 1},  // open league, config, password
};
static const tm_item sfp2_stag[] = {
    PICK(56, 148, 210, 166, 1),             // SINGLE MATCH
    PICK(56, 166, 210, 184, 2),             // TAG MATCH
};
static const tm_item sfp2_stag3[] = {
    PICK(56, 148, 210, 166, 1),             // SINGLE MATCH
    PICK(56, 166, 210, 183, 2),             // TAG MATCH
    PICK(56, 183, 230, 200, 3),             // HANDICAP MATCH
};
static const tm_item sfp2_rules[] = {
    PICK(116, 34, 240, 62, 0),              // PLAYER
    PICK(116, 74, 240, 102, 1),             // TIME
    PICK(116, 114, 240, 142, 2),            // lumberjack
    PICK(116, 154, 240, 182, 3),            // rope check
    PICK(116, 194, 240, 222, 4),            // COM LEVEL
};
#define SFP2_CELL(c, r) {16 + 48 * c, 136 + 16 * r, 64 + 48 * c, 152 + 16 * r, c, r, 0, 0}
#define SFP2_ROW(r) SFP2_CELL(0, r), SFP2_CELL(1, r), SFP2_CELL(2, r), SFP2_CELL(3, r), SFP2_CELL(4, r)
static const tm_item sfp2_faces[] = { SFP2_ROW(0), SFP2_ROW(1), SFP2_ROW(2), SFP2_ROW(3), SFP2_ROW(4) };
static const tm_menu sfp2[] = {
    {.name = "title", .when = {{0x1FF4, 0xFF, 0xAD, 0}, {0x1FF5, 0xFF, 0x9F, 0}, {0x1FF8, 0xFF, 0x54, 0}}, .nwhen = 3,
     NO_CURSOR, .anywhere = SN_START, .hold = 4},
    {.name = "mode", SFP_STACK(0x1FF6, 0x18, 0xB6), .cursor = 0x039E, .mask = 0xFF, .cursor2 = TM_NONE,
     .cols = 3, .prev = SN_UP, .next = SN_DOWN, .prev2 = SN_LEFT, .next2 = SN_RIGHT, .confirm = SN_B,
     ITEMS(sfp2_modes), .hold = 4},
    {.name = "single / tag", SFP_STACK(0x1FF4, 0x9E, 0xD2), .cursor = 0x03A0, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_UP, .next = SN_DOWN, .confirm = SN_B, ITEMS(sfp2_stag), .hold = 4},
    {.name = "match type", .when = {{0x1FF4, 0xFF, 0x9E, 0}, {0x1FF5, 0xFF, 0x33, 0}, {0x1FF1, 0xFF, 0x1F, 0}},
     .nwhen = 3, .cursor = 0x03A0, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_UP, .next = SN_DOWN, .confirm = SN_B, ITEMS(sfp2_stag3), .hold = 4},
    {.name = "rules", SFP_STACK(0x1FF4, 0x8A, 0x19), .cursor = 0x0550, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_UP, .next = SN_DOWN, .confirm = SN_B, ITEMS(sfp2_rules), .anywhere = SN_START, .hold = 4},
#define SFP2_FACES(lo, hi) \
    {.name = "wrestlers", SFP_STACK(0x1FF5, lo, hi), .cursor = 0x03BC, .mask = 0xFF, .cols = 5, \
     .cursor2 = TM_NONE, .prev = SN_LEFT, .next = SN_RIGHT, .prev2 = SN_UP, .next2 = SN_DOWN, .confirm = SN_B, \
     ITEMS(sfp2_faces), .hold = 4, .settle = 20}
    SFP2_FACES(0x58, 0xB1),
    SFP2_FACES(0x2B, 0xB2),
    {.name = "match card", SFP_STACK(0x1FF4, 0x80, 0xDE), NO_CURSOR, .anywhere = SN_B, .hold = 4},
    {.name = "match card", SFP_STACK(0x1FF4, 0x80, 0x69), NO_CURSOR, .anywhere = SN_B, .hold = 4},
};

// ---------------------------------------------------------------------------
// Fire Pro Wrestling 3: Legend Bout (PC Engine, 1992). Everything happens on
// one settings screen, one field after another; the return address at
// $1FA/$1FB tells which field is being set (and $1F8/$1F9 for the four
// switches at the bottom), $1F7 is the cursor. Times, falls and switches
// change with RIGHT; I accepts a field. The wrestler grid (5 x 6, cursor
// $1F5) picks 1P's wrestler and then the opponent.

#define FP3_AT(lo, hi) .when = {{0x1FA, 0xFF, lo, 0}, {0x1FB, 0xFF, hi, 0}}, .nwhen = 2
#define FP3_SWITCH(lo, hi) .when = {{0x1FA, 0xFF, 0xC5, 0}, {0x1FB, 0xFF, 0x7D, 0}, \
                                    {0x1F8, 0xFF, lo, 0}, {0x1F9, 0xFF, hi, 0}}, .nwhen = 4
static const tm_item fp3_modes[] = {
    PICK(8, 18, 128, 41, 0),                 // EXHIBITION MATCH
    PICK(8, 42, 128, 65, 1),                 // WORLD CHAMPIONSHIP
    PICK(8, 66, 128, 89, 2),                 // LEAGUE
    PICK(8, 90, 128, 113, 3),                // ELIMINATION MATCH
    PICK(8, 114, 128, 137, 4),               // WRESTLER EDIT
    PICK(8, 138, 128, 161, 5),               // PASSWORD
};
static const tm_item fp3_types[] = {
    PICK(134, 14, 172, 38, 0),               // SINGLE
    PICK(172, 14, 208, 38, 1),               // TAG
    PICK(208, 14, 254, 38, 2),               // HANDICAP
};
static const tm_item fp3_players1[] = {
    PICK(134, 58, 254, 84, 0),               // 1P vs CP
    PICK(134, 89, 254, 115, 1),              // 1P vs 2P
};
static const tm_item fp3_players5[] = {
    PICK(134, 44, 254, 60, 0), PICK(134, 60, 254, 76, 1), PICK(134, 76, 254, 92, 2),
    PICK(134, 92, 254, 108, 3), PICK(134, 108, 254, 124, 4),
};
static const tm_item fp3_time[] = { PRESS(134, 131, 198, 151, PCE_RIGHT) };
static const tm_item fp3_falls[] = { PRESS(198, 131, 256, 151, PCE_RIGHT) };
static const tm_item fp3_switch0[] = { PRESS(134, 157, 256, 173, PCE_RIGHT) };
static const tm_item fp3_switch1[] = { PRESS(134, 173, 256, 189, PCE_RIGHT) };
static const tm_item fp3_switch2[] = { PRESS(134, 189, 256, 205, PCE_RIGHT) };
static const tm_item fp3_switch3[] = { PRESS(134, 205, 256, 221, PCE_RIGHT) };
#define FP3_CELL(c, r) {16 + 44 * c, 120 + 16 * r, 60 + 44 * c, 136 + 16 * r, c, r, 0, 0}
#define FP3_ROW(r) FP3_CELL(0, r), FP3_CELL(1, r), FP3_CELL(2, r), FP3_CELL(3, r), FP3_CELL(4, r)
static const tm_item fp3_grid[] = { FP3_ROW(0), FP3_ROW(1), FP3_ROW(2), FP3_ROW(3), FP3_ROW(4), FP3_ROW(5) };
static const tm_menu fp3[] = {
    {.name = "title", FP3_AT(0xBB, 0x54), NO_CURSOR, .anywhere = PCE_RUN, .hold = 4},
    {.name = "mode", FP3_AT(0x63, 0x56), .cursor = 0x1F7, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = PCE_UP, .next = PCE_DOWN, .confirm = PCE_I, ITEMS(fp3_modes), .hold = 4},
    {.name = "match type", FP3_AT(0x3C, 0x7C), .cursor = 0x1F7, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = PCE_LEFT, .next = PCE_RIGHT, .confirm = PCE_I, ITEMS(fp3_types), .anywhere = PCE_I, .hold = 4},
    {.name = "players", .when = {{0x1FA, 0xFF, 0xA2, 0}, {0x1FB, 0xFF, 0x7C, 0}, {0x15, 0xFF, 0, 0}}, .nwhen = 3,
     .cursor = 0x1F7, .mask = 0xFF, .cursor2 = TM_NONE, .prev = PCE_UP, .next = PCE_DOWN, .confirm = PCE_I,
     ITEMS(fp3_players1), .anywhere = PCE_I, .hold = 4},
    {.name = "players", FP3_AT(0xA2, 0x7C), .cursor = 0x1F7, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = PCE_UP, .next = PCE_DOWN, .confirm = PCE_I, ITEMS(fp3_players5), .anywhere = PCE_I, .hold = 4},
    {.name = "time", FP3_AT(0x1E, 0x7D), NO_CURSOR, ITEMS(fp3_time), .anywhere = PCE_I, .hold = 4},
    {.name = "falls", FP3_AT(0x7A, 0x7D), NO_CURSOR, ITEMS(fp3_falls), .anywhere = PCE_I, .hold = 4},
    {.name = "lumberjack", FP3_SWITCH(0xD7, 0x6E), NO_CURSOR, ITEMS(fp3_switch0), .anywhere = PCE_I, .hold = 4},
    {.name = "rope breaks", FP3_SWITCH(0x28, 0x6F), NO_CURSOR, ITEMS(fp3_switch1), .anywhere = PCE_I, .hold = 4},
    {.name = "computer level", FP3_SWITCH(0x7A, 0x6F), NO_CURSOR, ITEMS(fp3_switch2), .anywhere = PCE_I, .hold = 4},
    {.name = "watch mode", FP3_SWITCH(0xCE, 0x6F), NO_CURSOR, ITEMS(fp3_switch3), .anywhere = PCE_I, .hold = 4},
    {.name = "wrestlers", .when = {{0x1FA, 0xFF, 0x3C, 0}, {0x1FB, 0xFF, 0x7E, 0}, {0x1F8, 0xFF, 0xAA, 0},
     {0x1F9, 0xFF, 0x74, 0}}, .nwhen = 4, .cursor = 0x1F5, .mask = 0xFF, .cols = 5, .cursor2 = TM_NONE,
     .prev = PCE_LEFT, .next = PCE_RIGHT, .prev2 = PCE_UP, .next2 = PCE_DOWN, .confirm = PCE_I,
     ITEMS(fp3_grid), .hold = 4},
    {.name = "match card", FP3_AT(0xF0, 0x7E), NO_CURSOR, .anywhere = PCE_I, .hold = 4},
};

// ---------------------------------------------------------------------------
// WWF WrestleMania (DOS, 1991). Linear addresses (the program always loads
// at the same place). The word at $13F4 is the routine running the screen:
// 1CEA the arena intro (fire starts), 2E4C the menu (cursor $342A: 0 COMPETE
// FOR BELT, 1 PRACTICE) and the loading screen ($0B56 is 1 there), 137A / 16A4 / 19CE the bios of the three wrestlers
// you can be (left / right turn the page, fire picks), 2E8C the TV before a
// match (and PLAYER 1 SELECT): $2F75 1 and $2F6F 0 while a reply is being chosen. Keys are the
// board's input bits (Q / A / O / P / Space in this game's key map).

#define DOS_UP 0x01
#define DOS_DOWN 0x02
#define DOS_LEFT 0x04
#define DOS_RIGHT 0x08
#define DOS_FIRE 0x10
#define WM91_AT(lo, hi) {0x13F4, 0xFF, lo, 0}, {0x13F5, 0xFF, hi, 0}
static const tm_item wm91_menu[] = {
    PICK(120, 78, 520, 114, 0),             // COMPETE FOR BELT
    PICK(120, 122, 520, 150, 1),            // PRACTICE
};
static const tm_item wm91_pages[] = {
    PRESS(0, 0, 200, 200, DOS_LEFT),        // the wrestler before
    PRESS(200, 0, 440, 200, DOS_FIRE),      // this one
    PRESS(440, 0, 640, 200, DOS_RIGHT),     // the next
};
#define WM91_BIO(lo, hi) \
    {.name = "wrestlers", .when = {WM91_AT(lo, hi)}, .nwhen = 2, NO_CURSOR, ITEMS(wm91_pages), .hold = 6}
static const tm_menu wm91[] = {
    {.name = "intro", .when = {WM91_AT(0xEA, 0x1C)}, .nwhen = 2, NO_CURSOR, .anywhere = DOS_FIRE, .hold = 6},
    {.name = "menu", .when = {WM91_AT(0x4C, 0x2E), {0x0B56, 0xFF, 0, 0}}, .nwhen = 3, .cursor = 0x342A, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = DOS_UP, .next = DOS_DOWN, .confirm = DOS_FIRE, ITEMS(wm91_menu), .hold = 6, .settle = 6},
    WM91_BIO(0x7A, 0x13),
    WM91_BIO(0xA4, 0x16),
    WM91_BIO(0xCE, 0x19),
    {.name = "reply", .when = {WM91_AT(0x8C, 0x2E), {0x2F75, 0xFF, 1, 0}, {0x2F6F, 0xFF, 0, 0}}, .nwhen = 4, NO_CURSOR,
     ITEMS(wm91_pages), .hold = 6},
    {.name = "TV", .when = {WM91_AT(0x8C, 0x2E)}, .nwhen = 2, NO_CURSOR, .anywhere = DOS_FIRE, .hold = 6},
};

// ---------------------------------------------------------------------------
// WWF European Rampage Tour (DOS, 1992), started by WWF.COM. Linear
// addresses; the screens are told apart by the return addresses at the
// bottom of the game's stack ($126CC-$126CF): 1E96 / 06CF the menu (cursor
// $45F6), 1E99 / 06CF the choice of controls, 0213 / 06CF centring the
// joystick, 1F05 / 06DE picking the first wrestler (cursor $E4A0: Savage,
// Warrior, Hogan, Hart) and 1FB1 / 06DE his partner ($E4A2), 06FA in $126CE
// the event centre. The menu is moved with the
// arrows; Space (or fire) picks.

#define ERT_AT(lo, hi, lo2, hi2) {0x126CC, 0xFF, lo, 0}, {0x126CD, 0xFF, hi, 0}, {0x126CE, 0xFF, lo2, 0}, {0x126CF, 0xFF, hi2, 0}
static const tm_item ert_menu[] = {
    PICK(30, 94, 610, 118, 0),              // 1P TAG TEAM CONTEST
    PICK(30, 130, 610, 154, 1),             // 2P TAG TEAM CONTEST
    PICK(30, 166, 610, 192, 2),             // 2P PRACTICE MATCH
};
static const tm_item ert_team[] = {
    PICK(0, 0, 150, 84, 0), PICK(150, 0, 320, 84, 1), PICK(320, 0, 490, 84, 2), PICK(490, 0, 640, 84, 3),
};
static const tm_menu ert[] = {
    {.name = "menu", .when = {ERT_AT(0x96, 0x1E, 0xCF, 0x06)}, .nwhen = 4, .cursor = 0x45F6, .mask = 0xFF,
     .cursor2 = TM_NONE, .prev = DOS_UP, .next = DOS_DOWN, .confirm = DOS_FIRE, ITEMS(ert_menu), .hold = 6, .settle = 6},
    {.name = "controls", .when = {ERT_AT(0x99, 0x1E, 0xCF, 0x06)}, .nwhen = 4, NO_CURSOR, .anywhere = DOS_FIRE, .hold = 6},
    {.name = "joystick", .when = {ERT_AT(0x13, 0x02, 0xCF, 0x06)}, .nwhen = 4, NO_CURSOR, .anywhere = DOS_FIRE, .hold = 6},
    {.name = "first wrestler", .when = {ERT_AT(0x05, 0x1F, 0xDE, 0x06)}, .nwhen = 4, .cursor = 0xE4A0, .mask = 0xFF,
     .cursor2 = TM_NONE, .prev = DOS_LEFT, .next = DOS_RIGHT, .confirm = DOS_FIRE, ITEMS(ert_team), .hold = 6, .settle = 6},
    {.name = "partner", .when = {ERT_AT(0xB1, 0x1F, 0xDE, 0x06)}, .nwhen = 4, .cursor = 0xE4A2, .mask = 0xFF,
     .cursor2 = TM_NONE, .prev = DOS_LEFT, .next = DOS_RIGHT, .confirm = DOS_FIRE, ITEMS(ert_team), .hold = 6, .settle = 6},
    {.name = "event centre", .when = {{0x126CE, 0xFF, 0xFA, 0}, {0x126CF, 0xFF, 0x06, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = DOS_FIRE, .hold = 6},
};

// ---------------------------------------------------------------------------
// Kinnikuman: Dirty Challenger (Super NES, 1992). The screens are told apart
// by the call stack at $03F8-$03FF: $03FC/$03FD 9B D9 on the title menu
// (cursor $03FA), CB D9 on the 1P menu (same cursor), $03FC B1 on the
// character select (cursor $1600, counting in twos), and $03F8/$03F9 E8 70 in
// the story talk between bouts, which A moves on. The game only reads the
// pad now and then, so keys are held.

static const tm_item kdc_title[] = {
    PICK(56, 132, 170, 147, 0),             // 1P MODE
    PICK(56, 148, 170, 163, 1),             // VS MODE
    PICK(56, 164, 170, 179, 2),             // OPTION MODE
};
static const tm_item kdc_1p[] = {
    PICK(56, 132, 170, 147, 0),             // SCENARIO
    PICK(56, 148, 170, 163, 1),             // TEAM BATTLE
};
static const tm_item kdc_faces[] = {
    PICK(26, 56, 88, 120, 0),  PICK(96, 56, 158, 120, 2),  PICK(168, 56, 230, 120, 4),
    PICK(26, 136, 88, 200, 6), PICK(96, 136, 158, 200, 8), PICK(168, 136, 230, 200, 10),
};
static const tm_menu kdc[] = {
    {.name = "title", .when = {{0x03FC, 0xFF, 0x9B}, {0x03FD, 0xFF, 0xD9}}, .nwhen = 2, .cursor = 0x03FA,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_START,
     ITEMS(kdc_title), .hold = 20},
    {.name = "1P mode", .when = {{0x03FC, 0xFF, 0xCB}, {0x03FD, 0xFF, 0xD9}}, .nwhen = 2, .cursor = 0x03FA,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_START,
     ITEMS(kdc_1p), .hold = 20},
    {.name = "characters", .when = {{0x03FC, 0xFF, 0xB1}, {0x03FB, 0xFF, 0xC5}}, .nwhen = 2,
     .cursor = 0x1600, .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_LEFT, .next = SN_RIGHT,
     .confirm = SN_START, ITEMS(kdc_faces), .hold = 20},
    {.name = "story", .when = {{0x03F8, 0xFF, 0xE8}, {0x03F9, 0xFF, 0x70}}, .nwhen = 2, NO_CURSOR,
     .anywhere = SN_A, .hold = 6},
};

// ---------------------------------------------------------------------------
// WWF Super WrestleMania (Super NES, 1992). $0006 is the scene: 06 the
// opening, 00 title, 0A
// the belt menus, 02 the wrestler select. The belt menus share one cursor,
// $0034, counting lines in twos across all of them: players 0 / 2, match 4 /
// 6 / 8, difficulty 0C / 0E / 10. The wrestlers stand in two rows of five
// that scroll sideways, two columns on screen: $0504 = row * 5 + column and
// $0502 the first column shown, times two. START picks on the belt, A a wrestler.
static const tm_item swm_players[] = {PICK(40, 58, 216, 76, 0x00), PICK(40, 76, 216, 94, 0x02)};
static const tm_item swm_match[] = {PICK(60, 128, 196, 146, 0x04), PICK(60, 146, 196, 162, 0x06), PICK(60, 162, 196, 182, 0x08)};
static const tm_item swm_level[] = {PICK(60, 100, 196, 118, 0x0C), PICK(60, 118, 196, 134, 0x0E), PICK(60, 134, 196, 152, 0x10)};
static const tm_item swm_faces[] = {
    {24, 4, 128, 100, 0, 0, 0, 0}, {128, 4, 232, 100, 1, 0, 0, 0},
    {24, 100, 128, 196, 0, 1, 0, 0}, {128, 100, 232, 196, 1, 1, 0, 0},
};
static const tm_menu swm[] = {
    {.name = "intro", WHEN1(0x0006, 0x06), NO_CURSOR, .anywhere = SN_START, .hold = 4},
    {.name = "title", WHEN1(0x0006, 0x00), NO_CURSOR, .anywhere = SN_START, .hold = 4},
    {.name = "players", .when = {{0x0006, 0xFF, 0x0A, 0}, {0x0034, 0xFD, 0x00, 0}}, .nwhen = 2, .cursor = 0x0034,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_START, ITEMS(swm_players),
     .hold = 4},
    {.name = "match", .when = {{0x0006, 0xFF, 0x0A, 0}, {0x0034, 0x0C, 0x0C, 1}, {0x0034, 0x0E, 0x00, 1},
     {0x0034, 0xFF, 0x02, 1}}, .nwhen = 4, .cursor = 0x0034, .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP,
     .next = SN_DOWN, .confirm = SN_START, ITEMS(swm_match), .hold = 4},
    {.name = "difficulty", .when = {{0x0006, 0xFF, 0x0A, 0}, {0x0034, 0xFC, 0x0C, 0}}, .nwhen = 2, .cursor = 0x0034,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_START, ITEMS(swm_level),
     .hold = 4},
    {.name = "difficulty", .when = {{0x0006, 0xFF, 0x0A, 0}, {0x0034, 0xFF, 0x10, 0}}, .nwhen = 2, .cursor = 0x0034,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_START, ITEMS(swm_level),
     .hold = 4},
    {.name = "wrestlers", WHEN1(0x0006, 0x02), .cursor = 0x0504, .mask = 0xFF, .cols = 5, .cursor2 = TM_NONE,
     .scroll = 0x0502, .scroll_cols = 1, .scroll_shift = 1, .prev = SN_LEFT, .next = SN_RIGHT, .prev2 = SN_UP,
     .next2 = SN_DOWN, .confirm = SN_A, ITEMS(swm_faces), .hold = 4, .settle = 10},
};

// WWF Rage in the Cage (Mega-CD). C picks. The setup menus share one cursor
// (FF5679) and are told apart by the words their routine leaves under the
// stack top (FFFCD7..FFFCDF); the wrestler pick and the title by tiles in
// video RAM (C00000- here is the VDP's VRAM). A bit of MD pad: C = 0x20.
#define MD_C_KEY 0x20
#define MD_UP_KEY 0x01
#define MD_DOWN_KEY 0x02
#define MD_LEFT_KEY 0x04
#define MD_RIGHT_KEY 0x08
#define MD_START_KEY 0x80
#define RITC_STACK(a, b) {0xFFFCD7, 0xFF, a, 0}, {0xFFFCDB, 0xFF, b, 0}, {0xFFFCDE, 0xFF, 0x3A, 0}, {0xFFFCDF, 0xFF, 0x18, 0}
static const tm_item ritc_kind[] = {PICK(40, 4, 280, 27, 0), PICK(40, 28, 280, 51, 1), PICK(40, 52, 280, 75, 2), PICK(40, 76, 280, 99, 3)};
static const tm_item ritc_two[] = {PICK(40, 4, 280, 27, 0), PICK(40, 28, 280, 51, 1)};
static const tm_item ritc_opp[] = {PICK(40, 28, 280, 51, 0), PICK(40, 52, 280, 75, 1)};
static const tm_item ritc_diff[] = {
    PICK(30, 30, 63, 60, 0), PICK(64, 30, 86, 60, 1), PICK(87, 30, 108, 60, 2), PICK(109, 30, 131, 60, 3),
    PICK(132, 30, 153, 60, 4), PICK(154, 30, 176, 60, 5), PICK(177, 30, 198, 60, 6), PICK(199, 30, 221, 60, 7),
    PICK(222, 30, 250, 60, 8),
};
static const tm_item ritc_pick[] = {PRESS(0, 0, 99, 223, MD_UP_KEY), PRESS(220, 0, 319, 223, MD_DOWN_KEY), PRESS(100, 0, 219, 223, MD_C_KEY)};
#define RITC_LIST .cursor = 0xFF5679, .mask = 0xFF, .cursor2 = TM_NONE, .confirm = MD_C_KEY, .hold = 8, .settle = 8
static const tm_menu ritc[] = {
    // the attract sequence (logos, the title, video clips): START, which the title and the clips take
    {.name = "title", .when = {{0xFFFCDD, 0xFF, 0xFF, 0}, {0xFFFCDE, 0xFF, 0x52, 0}, {0xFFFCDF, 0xFF, 0x82, 0}}, .nwhen = 3,
     NO_CURSOR, .anywhere = MD_START_KEY, .hold = 8},
    {.name = "kind of match", .when = {RITC_STACK(0x00, 0x01)}, .nwhen = 4, RITC_LIST, .prev = MD_UP_KEY, .next = MD_DOWN_KEY,
     ITEMS(ritc_kind)},
    {.name = "players", .when = {RITC_STACK(0x05, 0x01)}, .nwhen = 4, RITC_LIST, .prev = MD_UP_KEY, .next = MD_DOWN_KEY,
     ITEMS(ritc_two)},
    {.name = "opponent", .when = {RITC_STACK(0x0D, 0x04)}, .nwhen = 4, RITC_LIST, .prev = MD_UP_KEY, .next = MD_DOWN_KEY,
     ITEMS(ritc_opp)},
    {.name = "difficulty", .when = {{0xFFFCDA, 0xFF, 0x2D, 0}, {0xFFFCDB, 0xFF, 0x98, 0}, {0xFFFCDE, 0xFF, 0x3A, 0},
                                    {0xFFFCDF, 0xFF, 0x18, 0}}, .nwhen = 4, RITC_LIST, .prev = MD_LEFT_KEY,
     .next = MD_RIGHT_KEY, ITEMS(ritc_diff)},
    {.name = "wrestler", .when = {{0xC0E6B1, 0xFF, 0x7B, 0}}, .nwhen = 1, NO_CURSOR, ITEMS(ritc_pick), .hold = 8},
};

// Super Fire Pro Wrestling III: Final Bout (Super NES). B picks. The word at
// 7E0090 says which screen is up: 93A3 the title (7E036B = 00), the mode
// list (7E036B = A0, cursor 7E0056) and the single / tag / handicap list
// beside it (7E036B = AA; cursor a sprite's Y, 7E0052); 933A the rules
// (cursor 7E0056: 5 players, 6 / 7 the two toggles, 8 match, 9 / 10 time
// and falls, 11 referee, 12 timing, 13 COM level, 14 NEXT; B changes the
// row, NEXT goes on; DOWN steps over 7 and 10, so those are left to the pad); A0D7 the
// wrestler list, which scrolls round 57 names with the picked one in the
// middle (7E0AD0), first the player's and then the computer's; A15E the
// match card.
static const tm_item sfp3_modes[] = {
    PICK(32, 44, 150, 67, 0), PICK(32, 68, 150, 91, 1), PICK(32, 92, 150, 115, 2), PICK(32, 116, 150, 139, 3),
    PICK(32, 140, 150, 163, 4), PICK(32, 164, 150, 187, 5),
};
static const tm_item sfp3_kinds[] = {PICK(150, 44, 240, 67, 47), PICK(150, 68, 240, 91, 71), PICK(150, 92, 240, 115, 95)};
static const tm_item sfp3_rules[] = {
    PICK(16, 104, 127, 119, 6), PICK(16, 120, 240, 135, 8), PICK(16, 136, 159, 151, 9), PICK(16, 152, 240, 167, 11),
    PICK(16, 168, 240, 183, 12), PICK(16, 184, 240, 199, 13), PICK(16, 200, 240, 215, 14),
};
static const tm_item sfp3_list[] = {  // rows above and below the picked name, as steps round the list
    {152, 16, 240, 31, 0, 51, 0}, {152, 32, 240, 47, 0, 52, 0}, {152, 48, 240, 63, 0, 53, 0}, {152, 64, 240, 79, 0, 54, 0},
    {152, 80, 240, 95, 0, 55, 0}, {152, 96, 240, 111, 0, 56, 0}, {152, 112, 240, 127, 0, 0, 0}, {152, 128, 240, 143, 0, 1, 0},
    {152, 144, 240, 159, 0, 2, 0}, {152, 160, 240, 175, 0, 3, 0}, {152, 176, 240, 191, 0, 4, 0}, {152, 192, 240, 207, 0, 5, 0},
};
#define SFP3_AT(lo, hi) {0x7E0090, 0xFF, lo, 0}, {0x7E0091, 0xFF, hi, 0}
static const tm_menu sfp3[] = {
    {.name = "title", .when = {SFP3_AT(0xA3, 0x93), {0x7E036B, 0xFF, 0x00, 0}}, .nwhen = 3, NO_CURSOR,
     .anywhere = SN_START, .hold = 6},
    {.name = "modes", .when = {SFP3_AT(0xA3, 0x93), {0x7E036B, 0xFF, 0xA0, 0}}, .nwhen = 3, .cursor = 0x7E0056,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_B, ITEMS(sfp3_modes), .hold = 6,
     .settle = 6},
    {.name = "single / tag", .when = {SFP3_AT(0xA3, 0x93), {0x7E036B, 0xFF, 0xAA, 0}}, .nwhen = 3, .cursor = 0x7E0052,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_B, ITEMS(sfp3_kinds), .hold = 6,
     .settle = 6},
    // the rules screen keeps 7E036B = FF (A8 on NEXT); after B on a row it stays in another state (8F51)
    // until the next B. 7E0090 = A3 is the single / tag list, whose 7E036B (AA) also has bit 3.
    {.name = "rules", .when = {{0x7E036B, 0x08, 0x08, 0}, {0x7E0056, 0xF0, 0x00, 0}, {0x7E0090, 0xFF, 0xA3, 1}}, .nwhen = 3,
     .cursor = 0x7E0056, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_UP, .next = SN_DOWN, .confirm = SN_B, ITEMS(sfp3_rules), .hold = 6, .settle = 6},
    {.name = "wrestler", .when = {SFP3_AT(0xD7, 0xA0)}, .nwhen = 2, .cursor = TM_NONE, .cursor2 = 0x7E0AD0, .mask2 = 0xFF,
     .scroll = 0x7E0AD0, .scroll_wrap = 57, .wrap_walk = 1, .prev2 = SN_UP, .next2 = SN_DOWN, .confirm = SN_B,
     ITEMS(sfp3_list), .anywhere = SN_B, .hold = 6, .settle = 6},
    {.name = "match card", .when = {SFP3_AT(0x5E, 0xA1)}, .nwhen = 2, NO_CURSOR, .anywhere = SN_B, .hold = 6},
};

// Onita Atsushi FMW (Super NES). Title: 7E0064 = 00 with 7E00C7 = 22,
// 7E001B = 6C and 7E003F = 21 (before that, START skips the intro); its
// two lines (story, two players) are picked by a sprite whose Y is 7E0922.
// The wrestler pick (7E0064 = 01, 7E000C = 03, 7E00CC = 00) is a 2 x 2 of
// portraits, column 7E0003, row 7E0006. The versus screen after it has
// 7E00CC = 20 and waits for START.
static const tm_item fmw_title[] = {PICK(80, 164, 176, 181, 168), PICK(80, 182, 176, 199, 186)};
static const tm_item fmw_pick[] = {
    {0, 0, 127, 111, 0, 0, 0}, {128, 0, 255, 111, 1, 0, 0}, {0, 112, 127, 223, 0, 1, 0}, {128, 112, 255, 223, 1, 1, 0},
};
static const tm_menu fmw[] = {
    {.name = "intro", .when = {{0x7E0064, 0xFF, 0x00, 0}, {0x7E001B, 0xFF, 0x6C, 1}}, .nwhen = 2, NO_CURSOR,
     .anywhere = SN_START, .hold = 6},
    {.name = "title", .when = {{0x7E0064, 0xFF, 0x00, 0}, {0x7E00C7, 0xFF, 0x22, 0}, {0x7E001B, 0xFF, 0x6C, 0}, {0x7E003F, 0xFF, 0x21, 0}},
     .nwhen = 4,
     .cursor = 0x7E0922,
     .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_START, ITEMS(fmw_title),
     .anywhere = SN_START, .hold = 6, .settle = 6},
    {.name = "wrestler", .when = {{0x7E0064, 0xFF, 0x01, 0}, {0x7E000C, 0xFF, 0x03, 0}, {0x7E00CC, 0xFF, 0x00, 0}}, .nwhen = 3,
     .cursor = 0x7E0003, .mask = 0xFF, .cursor2 = 0x7E0006, .mask2 = 0xFF, .prev = SN_LEFT, .next = SN_RIGHT,
     .prev2 = SN_UP, .next2 = SN_DOWN, .confirm = SN_START, ITEMS(fmw_pick), .hold = 6, .settle = 6},
    {.name = "versus", .when = {{0x7E0064, 0xFF, 0x01, 0}, {0x7E00CC, 0xFF, 0x20, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = SN_START, .hold = 6},
};

// Zen-Nippon Pro Wrestling: Fight da Pon (Super Famicom). 7E012C says which
// screen is up: 0D the title, 0F the scenario grid (3 x 2, cursor 7E066A),
// 01 the battle mode's wrestler pick (with 7E0108 = A0; the password
// screen is 01 too) (7E0077 = 09 the player's, 0A the other side's; LEFT / RIGHT turn the portraits, A picks). The title's three
// two-line menus (GAME START / PASSWORD, SCENARIO / BATTLE, 1P VS 2P / 1P
// VS COM) share one cursor, 7E05E4: 00 / 20, 40 / 60, 80 / A0, so a tap
// only sets bit 5. START picks on the title and the grid. The scenarios
// themselves are talk and board play, left to the pad.
static const tm_item fdp_title[] = {
    {60, 170, 200, 187, 0x00, -1, 0, 0x20}, {60, 188, 200, 206, 0x20, -1, 0, 0x20},
};
static const tm_item fdp_grid[] = {
    {12, 28, 84, 104, 0, 0, 0}, {88, 28, 164, 104, 1, 0, 0}, {168, 28, 244, 104, 2, 0, 0},
    {12, 105, 84, 182, 0, 1, 0}, {88, 105, 164, 182, 1, 1, 0}, {168, 105, 244, 182, 2, 1, 0},
};
static const tm_item fdp_wrestler[] = {
    PRESS(0, 40, 85, 160, SN_LEFT), PRESS(86, 40, 170, 160, SN_A), PRESS(171, 40, 255, 160, SN_RIGHT),
};
static const tm_menu fdp[] = {
    {.name = "title", WHEN1(0x7E012C, 0x0D), .cursor = 0x7E05E4, .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP,
     .next = SN_DOWN, .confirm = SN_START, ITEMS(fdp_title), .anywhere = SN_START, .hold = 6, .settle = 6},
    {.name = "scenario", WHEN1(0x7E012C, 0x0F), .cursor = 0x7E066A, .mask = 0xFF, .cursor2 = TM_NONE, .cols = 3,
     .prev = SN_LEFT, .next = SN_RIGHT, .prev2 = SN_UP, .next2 = SN_DOWN, .confirm = SN_START, ITEMS(fdp_grid),
     .hold = 6, .settle = 6},
    {.name = "player's wrestler", .when = {{0x7E012C, 0xFF, 0x01, 0}, {0x7E0108, 0xFF, 0xA0, 0}, {0x7E0077, 0xFF, 0x09, 0}},
     .nwhen = 3, NO_CURSOR, ITEMS(fdp_wrestler), .hold = 6},
    {.name = "other wrestler", .when = {{0x7E012C, 0xFF, 0x01, 0}, {0x7E0108, 0xFF, 0xA0, 0}, {0x7E0077, 0xFF, 0x0A, 0}},
     .nwhen = 3, NO_CURSOR, ITEMS(fdp_wrestler), .hold = 6},
};

// Super Fire Pro Wrestling Special (Super Famicom). B picks, A goes back.
// Its screens run as tasks; 7E0090-92 holds the routine the scheduler last
// called: A8 81 80 on the ONE MATCH / BATTLE ROYAL panels (with 7E088D =
// E7; D3 is the title), cursor 7E177C, 0C 4E C4 on the mode carousel
// (one mode shown at a time, UP / DOWN turn it: One Night Match, Edit,
// Tournament, Open League, Champion Road, Option). One Night Match's menu
// (7E12C7 = 00, the highlight's VRAM address in 7E0059) has its row in
// 7E1361; its option page (7E12C6 / 12C7 = A0 70) has the row in 7E15A7
// (6 next page, 7 OK, 8 cancel). The wrestler lists (7E0DF9 = 03; 7E1476 = 01
// while the player picks, 00 for the computer's) scroll with the picked name
// beside the arrows; the index, counting in twos, is 7E1436 for the player
// and 7E1438 for the computer. The options screens are drawn in the
// interlaced hi-res mode.
static const tm_item sfps_carousel[] = {
    PRESS(0, 0, 255, 69, SN_UP), PRESS(0, 70, 255, 160, SN_B), PRESS(0, 161, 255, 223, SN_DOWN),
};
static const tm_item sfps_panels[] = {PICK(60, 16, 196, 112, 0), PICK(60, 114, 196, 210, 1)};
static const tm_item sfps_onm[] = {
    PICK(0, 54, 220, 78, 0), PICK(0, 79, 220, 150, 1), PICK(0, 158, 220, 180, 2), PICK(0, 181, 220, 205, 3),
};
static const tm_item sfps_opt[] = {
    PICK(0, 54, 250, 75, 0), PICK(0, 76, 250, 99, 1), PICK(0, 100, 250, 123, 2), PICK(0, 124, 250, 147, 3),
    PICK(0, 148, 250, 171, 4), PICK(0, 172, 166, 195, 5), PICK(0, 196, 166, 219, 6),
    PICK(167, 172, 255, 195, 7), PICK(167, 196, 255, 219, 8),
};
static const tm_item sfps_list1[] = {  // rows above and below the arrows, as steps round the list
    {67, 62, 108, 73, 0, 123, 0},
    {67, 74, 108, 85, 0, 124, 0},
    {67, 86, 108, 97, 0, 125, 0},
    {67, 98, 108, 109, 0, 126, 0},
    {67, 110, 108, 121, 0, 127, 0},
    {67, 122, 108, 133, 0, 0, 0},
    {67, 134, 108, 145, 0, 1, 0},
    {67, 146, 108, 157, 0, 2, 0},
    {67, 158, 108, 169, 0, 3, 0},
    {67, 170, 108, 181, 0, 4, 0},
    {67, 182, 108, 193, 0, 5, 0},
};
static const tm_item sfps_list2[] = {
    {147, 62, 189, 73, 0, 123, 0},
    {147, 74, 189, 85, 0, 124, 0},
    {147, 86, 189, 97, 0, 125, 0},
    {147, 98, 189, 109, 0, 126, 0},
    {147, 110, 189, 121, 0, 127, 0},
    {147, 122, 189, 133, 0, 0, 0},
    {147, 134, 189, 145, 0, 1, 0},
    {147, 146, 189, 157, 0, 2, 0},
    {147, 158, 189, 169, 0, 3, 0},
    {147, 170, 189, 181, 0, 4, 0},
    {147, 182, 189, 193, 0, 5, 0},
};
#define SFPS_AT(a, b, c) {0x7E0090, 0xFF, a, 0}, {0x7E0091, 0xFF, b, 0}, {0x7E0092, 0xFF, c, 0}
#define SFPS_LIST(addr) .cursor = TM_NONE, .cursor2 = addr, .mask2 = 0xFF, .scroll = addr, .scroll_wrap = 128, \
    .scroll_shift = 1, .wrap_walk = 1, .prev2 = SN_UP, .next2 = SN_DOWN, .confirm = SN_B, .hold = 6, .settle = 6
static const tm_menu sfps[] = {
    {.name = "title", WHEN1(0x7E088D, 0xD3), NO_CURSOR,
     .anywhere = SN_START, .hold = 8},
    {.name = "one match / battle royal", .when = {SFPS_AT(0xA8, 0x81, 0x80), {0x7E088D, 0xFF, 0xE7, 0}}, .nwhen = 4,
     .cursor = 0x7E177C, .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_B,
     ITEMS(sfps_panels), .hold = 8, .settle = 6},
    {.name = "modes", .when = {SFPS_AT(0x0C, 0x4E, 0xC4)}, .nwhen = 3, NO_CURSOR, ITEMS(sfps_carousel), .hold = 8},
    {.name = "one night match", .when = {{0x7E12C7, 0xFF, 0x00, 0}, {0x7E0059, 0xFC, 0x6C, 0}, {0x7E0DF9, 0xFF, 0x00, 0}},
     .nwhen = 3, .cursor = 0x7E1361, .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_B,
     ITEMS(sfps_onm), .hold = 8, .settle = 6},
    {.name = "options", .when = {{0x7E12C6, 0xFF, 0xA0, 0}, {0x7E12C7, 0xFF, 0x70, 0}}, .nwhen = 2,
     .cursor = 0x7E15A7, .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_B,
     ITEMS(sfps_opt), .hold = 8, .settle = 6},
    {.name = "player's wrestler", .when = {{0x7E0DF9, 0xFF, 0x03, 0}, {0x7E1476, 0xFF, 0x01, 0}}, .nwhen = 2,
     SFPS_LIST(0x7E1436), ITEMS(sfps_list1)},
    {.name = "computer's wrestler", .when = {{0x7E0DF9, 0xFF, 0x03, 0}, {0x7E1476, 0xFF, 0x00, 0}}, .nwhen = 2,
     SFPS_LIST(0x7E1438), ITEMS(sfps_list2)},
};

// Fire Pro Joshi All Star Dream Slam (Super NES). 7E1A37 and 7E19ED say which
// screen is up: 1A37 = 00 the title, 45 the mode cards (1F once a card shows
// its note; B again goes on), ED the pairing, 19ED = 1C the wrestler strip,
// 32 (with 1A37 = 59) the match settings. B confirms, A and X back out. The
// mode cards and the strip share a cursor (7E1A2F: card, or face 0-7 on the
// strip's page; L and R turn the page). The pairing (7E1A31) steps with UP /
// DOWN (1P vs 2P, 1P vs COM, COM vs COM, ...); a 2P side picks on the second
// pad, so 1P vs COM is the one to play alone, and its COM side is picked on
// the same strip. LEFT / RIGHT there change the rules. On the settings 7E1A2F
// is the column and 7E1A31 the row, Y changes the setting and B starts.
static const tm_item joshi_modes[] = {
    PICK(6, 162, 40, 218, 0), PICK(46, 162, 80, 218, 1), PICK(86, 162, 120, 218, 2),
    PICK(132, 162, 166, 218, 3), PICK(172, 162, 206, 218, 4), PICK(212, 162, 246, 218, 5),
};
static const tm_item joshi_pairing[] = {
    PRESS(0, 150, 100, 223, SN_UP), PRESS(101, 150, 155, 223, SN_B), PRESS(156, 150, 255, 223, SN_DOWN),
    PRESS(0, 40, 255, 140, SN_RIGHT),
};
static const tm_item joshi_strip[] = {
    PICK(33, 160, 56, 210, 0), PICK(57, 160, 80, 210, 1), PICK(81, 160, 104, 210, 2), PICK(105, 160, 128, 210, 3),
    PICK(129, 160, 152, 210, 4), PICK(153, 160, 176, 210, 5), PICK(177, 160, 200, 210, 6), PICK(201, 160, 224, 210, 7),
    PRESS(0, 160, 30, 215, SN_L), PRESS(226, 160, 255, 215, SN_R),
};
static const tm_item joshi_settings[] = {
    {8, 48, 120, 80, 0, 0, 0}, {8, 81, 120, 112, 0, 1, 0}, {8, 113, 120, 146, 0, 2, 0},
    {136, 48, 248, 80, 1, 0, 0}, {136, 81, 248, 112, 1, 1, 0}, {136, 113, 248, 146, 1, 2, 0},
    PRESS(0, 155, 255, 223, SN_B),
};
#define JOSHI_MODES .cursor = 0x7E1A2F, .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_LEFT, .next = SN_RIGHT, \
    .confirm = SN_B, ITEMS(joshi_modes), .hold = 6, .settle = 6
static const tm_menu joshi[] = {
    {.name = "title", WHEN1(0x7E1A37, 0x00), NO_CURSOR, .anywhere = SN_START, .hold = 6},
    {.name = "mode", WHEN1(0x7E1A37, 0x45), JOSHI_MODES},
    {.name = "mode, note shown", WHEN1(0x7E1A37, 0x1F), JOSHI_MODES},
    {.name = "pairing", WHEN1(0x7E1A37, 0xED), NO_CURSOR, ITEMS(joshi_pairing), .hold = 6},
    {.name = "wrestler", WHEN1(0x7E19ED, 0x1C), .cursor = 0x7E1A2F, .mask = 0xFF, .cursor2 = TM_NONE,
     .prev = SN_LEFT, .next = SN_RIGHT, .confirm = SN_START, ITEMS(joshi_strip), .hold = 6, .settle = 8},
    {.name = "settings", .when = {{0x7E19ED, 0xFF, 0x32, 0}, {0x7E1A37, 0xFF, 0x59, 0}}, .nwhen = 2,
     .cursor = 0x7E1A2F, .mask = 0xFF, .cursor2 = 0x7E1A31, .mask2 = 0xFF, .prev = SN_LEFT, .next = SN_RIGHT,
     .prev2 = SN_UP, .next2 = SN_DOWN, .confirm = SN_Y, ITEMS(joshi_settings), .hold = 6, .settle = 6},
};

// WCW SuperBrawl Wrestling (Super NES). It wants keys held for 20 frames.
// One cursor (7E1850) for every list; 7E1852 is the list's length and 7E001D
// which list: main menu (06, 00), event (03, 02), kind of match (02, 01),
// "please select a wrestler" (001D = 03; it moves on by itself, so a press
// there would pick on the grid that follows), the wrestler grid (0C, four
// across), the profile's YES / NO (02 with 7E0018 = 8C), the match card
// (7E004D = 03).
#define SB_LIST(len, id) .when = {{0x7E1852, 0xFF, len, 0}, {0x7E001D, 0xFF, id, 0}}, .nwhen = 2, .cursor = 0x7E1850, \
    .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP, .next = SN_DOWN, .confirm = SN_START, .hold = 20, .settle = 10
static const tm_item sb_event[] = {PICK(8, 124, 150, 139, 0), PICK(8, 140, 150, 155, 1), PICK(8, 156, 150, 172, 2)};
static const tm_item sb_kind[] = {PICK(8, 124, 150, 139, 0), PICK(8, 140, 150, 156, 1)};
static const tm_item sb_grid[] = {
    {8, 8, 67, 75, 0, 0, 0}, {68, 8, 127, 75, 1, 0, 0}, {128, 8, 187, 75, 2, 0, 0}, {188, 8, 247, 75, 3, 0, 0},
    {8, 78, 67, 145, 0, 1, 0}, {68, 78, 127, 145, 1, 1, 0}, {128, 78, 187, 145, 2, 1, 0}, {188, 78, 247, 145, 3, 1, 0},
    {8, 148, 67, 215, 0, 2, 0}, {68, 148, 127, 215, 1, 2, 0}, {128, 148, 187, 215, 2, 2, 0}, {188, 148, 247, 215, 3, 2, 0},
};
static const tm_item sb_yesno[] = {PICK(0, 190, 60, 223, 0), PICK(196, 190, 255, 223, 1)};
static const tm_menu sb[] = {
    {.name = "main menu", .when = {{0x7E1852, 0xFF, 0x06, 0}, {0x7E001D, 0xFF, 0x00, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = SN_START, .hold = 20},
    {.name = "event", SB_LIST(3, 2), ITEMS(sb_event)},
    {.name = "kind of match", SB_LIST(2, 1), ITEMS(sb_kind)},
    {.name = "wrestler", SB_LIST(12, 0), .cols = 4, .prev = SN_LEFT, .next = SN_RIGHT, .prev2 = SN_UP, .next2 = SN_DOWN,
     ITEMS(sb_grid)},
    {.name = "yes or no", .when = {{0x7E1852, 0xFF, 0x02, 0}, {0x7E001D, 0xFF, 0x00, 0}, {0x7E0018, 0xFF, 0x8C, 0}}, .nwhen = 3,
     .cursor = 0x7E1850, .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_LEFT, .next = SN_RIGHT, .confirm = SN_START,
     ITEMS(sb_yesno), .hold = 20, .settle = 10},
    {.name = "match card", WHEN1(0x7E004D, 0x03), NO_CURSOR, .anywhere = SN_START, .hold = 20},
};

// Zen-Nippon Pro Wrestling (Super NES). 7E0064 says which screen is up: 03
// the title, 07 START / PASSWORD (7E0094 = 1) and then the mode list (cursor 7E1004, also the mode once picked), 05
// the settings, 13 the wrestler or team grid (cursor 7E1008, counting across
// the rows). The settings only take START with the cursor on the options
// column (7E10EC = 1), so a tap there moves it across first and starts with
// what is set (the level is changed on the pad). 7E0096 is the mode by the
// first game's numbering (Dash lists them in another order but numbers them
// the same): 1 and 3 are the tag modes, with the two-column team grid; the
// rest pick from the four-column singles grid. Dash keeps all of these in
// the same places.
static const tm_item zen_modes[] = {
    PICK(16, 22, 240, 45, 0), PICK(16, 46, 240, 69, 1), PICK(16, 70, 240, 93, 2), PICK(16, 94, 240, 117, 3),
    PICK(16, 118, 240, 141, 4), PICK(16, 142, 240, 165, 5), PICK(16, 166, 240, 189, 6),
};
static const tm_item zen_settings[] = {PICK(0, 0, 255, 223, 1)};
static const tm_item zen_singles[] = {
    {16, 52, 71, 70, 0, 0, 0}, {72, 52, 127, 70, 1, 0, 0}, {128, 52, 183, 70, 2, 0, 0},
    {184, 52, 239, 70, 3, 0, 0}, {16, 71, 71, 89, 0, 1, 0}, {72, 71, 127, 89, 1, 1, 0},
    {128, 71, 183, 89, 2, 1, 0}, {184, 71, 239, 89, 3, 1, 0}, {16, 90, 71, 108, 0, 2, 0},
    {72, 90, 127, 108, 1, 2, 0}, {128, 90, 183, 108, 2, 2, 0}, {184, 90, 239, 108, 3, 2, 0},
    {16, 109, 71, 127, 0, 3, 0}, {72, 109, 127, 127, 1, 3, 0}, {128, 109, 183, 127, 2, 3, 0},
    {184, 109, 239, 127, 3, 3, 0},
};
static const tm_item zen_teams[] = {
    {16, 52, 127, 70, 0, 0, 0}, {128, 52, 239, 70, 1, 0, 0}, {16, 71, 127, 89, 0, 1, 0},
    {128, 71, 239, 89, 1, 1, 0}, {16, 90, 127, 108, 0, 2, 0}, {128, 90, 239, 108, 1, 2, 0},
    {16, 109, 127, 127, 0, 3, 0}, {128, 109, 239, 127, 1, 3, 0},
};
static const tm_menu zen[] = {
    {.name = "title", .when = {{0x7E0064, 0xFF, 0x03, 0}, {0x7E0094, 0xFF, 0x01, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = SN_START, .hold = 6},
    {.name = "start or password", .when = {{0x7E0064, 0xFF, 0x07, 0}, {0x7E0094, 0xFF, 0x01, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = SN_START, .hold = 6},
    {.name = "modes", .when = {{0x7E0064, 0xFF, 0x07, 0}, {0x7E0094, 0xFF, 0x03, 0}}, .nwhen = 2, .cursor = 0x7E1004, .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_UP,
     .next = SN_DOWN, .confirm = SN_START, ITEMS(zen_modes), .hold = 6, .settle = 6},
    {.name = "settings", WHEN1(0x7E0064, 0x05), .cursor = 0x7E10EC, .mask = 0xFF, .cursor2 = TM_NONE, .prev = SN_LEFT,
     .next = SN_RIGHT, .confirm = SN_START, ITEMS(zen_settings), .hold = 6, .settle = 6},
    {.name = "wrestlers", .when = {{0x7E0064, 0xFF, 0x13, 0}, {0x7E0096, 0xFD, 0x01, 1}}, .nwhen = 2,
     .cursor = 0x7E1008, .mask = 0xFF, .cols = 4, .cursor2 = TM_NONE, .prev = SN_LEFT, .next = SN_RIGHT,
     .prev2 = SN_UP, .next2 = SN_DOWN, .confirm = SN_START, ITEMS(zen_singles), .hold = 6, .settle = 6},
    {.name = "teams", .when = {{0x7E0064, 0xFF, 0x13, 0}, {0x7E0096, 0xFD, 0x01, 0}}, .nwhen = 2,
     .cursor = 0x7E1008, .mask = 0xFF, .cols = 2, .cursor2 = TM_NONE, .prev = SN_LEFT, .next = SN_RIGHT,
     .prev2 = SN_UP, .next2 = SN_DOWN, .confirm = SN_START, ITEMS(zen_teams), .hold = 6, .settle = 6},
};

// WWF Royal Rumble (Super NES). 7E000C is the game's mode: 04 title, 08 the
// setup menus (7E0064 and 7E0048 both say which), 02 the wrestler picks, 06
// the match card. Each setup menu's cursor is 7E006A; the difficulty's is
// the number itself. In two-player games player 2 picks on the second pad.
#define RR_SETUP(n) .when = {{0x7E000C, 0xFF, 0x08, 0}, {0x7E0064, 0xFF, n, 0}, {0x7E0048, 0xFF, n, 0}}, .nwhen = 3, \
    .cursor = 0x7E006A, .mask = 0xFF, .cursor2 = TM_NONE, .confirm = SN_START, .hold = 6, .settle = 6
static const tm_item rr_kind[] = {PICK(48, 49, 208, 60, 0), PICK(48, 61, 208, 72, 1), PICK(48, 73, 208, 84, 2), PICK(48, 85, 208, 97, 3)};
static const tm_item rr_two[] = {PICK(48, 61, 208, 72, 0), PICK(48, 73, 208, 85, 1)};
static const tm_item rr_three[] = {PICK(48, 49, 208, 60, 0), PICK(48, 61, 208, 72, 1), PICK(48, 73, 208, 85, 2)};
static const tm_item rr_rules[] = {PICK(48, 49, 208, 60, 0), PICK(48, 61, 208, 72, 1), PICK(48, 73, 208, 85, 2)};
static const tm_item rr_diff[] = {
    PICK(56, 70, 71, 90, 1), PICK(72, 70, 83, 90, 2), PICK(84, 70, 96, 90, 3), PICK(97, 70, 109, 90, 4),
    PICK(110, 70, 122, 90, 5), PICK(123, 70, 135, 90, 6), PICK(136, 70, 149, 90, 7), PICK(150, 70, 162, 90, 8),
    PICK(163, 70, 175, 90, 9), PICK(176, 70, 200, 90, 10),
};
static const tm_item rr_pick[] = {PRESS(0, 0, 63, 223, SN_LEFT), PRESS(192, 0, 255, 223, SN_RIGHT), PRESS(64, 0, 191, 223, SN_START)};
static const tm_menu rr[] = {
    {.name = "title", WHEN1(0x7E000C, 0x04), NO_CURSOR, .anywhere = SN_START, .hold = 6},
    {.name = "kind of match", RR_SETUP(0), .prev = SN_UP, .next = SN_DOWN, ITEMS(rr_kind)},
    // one-on-one: one or two players; the team matches (7E089E, the kind) add two players vs the CPU
    {.name = "players", .when = {{0x7E000C, 0xFF, 0x08, 0}, {0x7E0064, 0xFF, 2, 0}, {0x7E0048, 0xFF, 2, 0}, {0x7E089E, 0xFF, 0, 0}},
     .nwhen = 4, .cursor = 0x7E006A, .mask = 0xFF, .cursor2 = TM_NONE, .confirm = SN_START, .hold = 6, .settle = 6,
     .prev = SN_UP, .next = SN_DOWN, ITEMS(rr_two)},
    {.name = "players (teams)", .when = {{0x7E000C, 0xFF, 0x08, 0}, {0x7E0064, 0xFF, 2, 0}, {0x7E0048, 0xFF, 2, 0}, {0x7E089E, 0xFF, 0, 1}},
     .nwhen = 4, .cursor = 0x7E006A, .mask = 0xFF, .cursor2 = TM_NONE, .confirm = SN_START, .hold = 6, .settle = 6,
     .prev = SN_UP, .next = SN_DOWN, ITEMS(rr_three)},
    {.name = "rules", RR_SETUP(4), .prev = SN_LEFT, .next = SN_RIGHT, ITEMS(rr_rules)},
    {.name = "difficulty", RR_SETUP(6), .prev = SN_LEFT, .next = SN_RIGHT, ITEMS(rr_diff)},
    {.name = "opponent", RR_SETUP(8), .prev = SN_LEFT, .next = SN_RIGHT, ITEMS(rr_two)},
    {.name = "wrestler", WHEN1(0x7E000C, 0x02), NO_CURSOR, ITEMS(rr_pick), .hold = 6},
    {.name = "match card", WHEN1(0x7E000C, 0x06), NO_CURSOR, .anywhere = SN_START, .hold = 6},
};

// Zen-Nippon Pro Wrestling Jet (Game Boy). DEF6 is the screen: E0 the title
// (START or PASSWORD; START is the default), B0 GAME SELECT and F6 LEVEL (one
// line each, RIGHT steps the value, START goes on). The wrestler grid is told
// by DE18-DE1B and DE83 (DEF6 wanders there); cursor C0EC across rows of
// four; A picks.
static const tm_item jet_value[] = {PRESS(0, 122, 159, 143, GB_RIGHT)};
static const tm_item jet_pick[] = {
    {0, 48, 39, 63, 0, 0, 0}, {40, 48, 79, 63, 1, 0, 0}, {80, 48, 119, 63, 2, 0, 0}, {120, 48, 159, 63, 3, 0, 0},
    {0, 64, 39, 79, 0, 1, 0}, {40, 64, 79, 79, 1, 1, 0}, {80, 64, 119, 79, 2, 1, 0}, {120, 64, 159, 79, 3, 1, 0},
};
static const tm_menu jet[] = {
    {.name = "title", .when = {{0xDEF6, 0xFF, 0xE0, 0}, {0xDEF8, 0xFF, 0xEE, 0}, {0xDE18, 0xFF, 0x70, 1}}, .nwhen = 3, NO_CURSOR,
     .anywhere = GB_START, .hold = 8},
    {.name = "game select", WHEN1(0xDEF6, 0xB0), NO_CURSOR, ITEMS(jet_value), .anywhere = GB_START, .hold = 8},
    {.name = "level", WHEN1(0xDEF6, 0xF6), NO_CURSOR, ITEMS(jet_value), .anywhere = GB_START, .hold = 8},
    {.name = "wrestler", .when = {{0xDE18, 0xFF, 0x70, 0}, {0xDE1A, 0xFF, 0x71, 0}, {0xDE1B, 0xFF, 0x72, 0}, {0xDE83, 0xFF, 0x03, 0}},
     .nwhen = 4, .cursor = 0xC0EC, .mask = 0xFF,
     .cols = 4, .cursor2 = TM_NONE, .prev = GB_LEFT, .next = GB_RIGHT, .prev2 = GB_UP, .next2 = GB_DOWN, .confirm = GB_A,
     ITEMS(jet_pick), .hold = 8, .settle = 10},
};

// WCW: The Main Event (Game Boy). DC71 is the screen: 2 the title, 3 single or
// elimination match (cursor DC7F), 4 which title (DC80), 5 time limit or
// falls (DC81), 6 the minutes (DC82), 7 the falls (DC83), 12 and 8 the
// wrestler picks (one portrait at a time), 9 the match card.
#define WCWME_LIST(scr, cur) .when = {{0xDC71, 0xFF, scr, 0}}, .nwhen = 1, .cursor = cur, .mask = 0xFF, .cursor2 = TM_NONE, \
    .prev = GB_UP, .next = GB_DOWN, .confirm = GB_START, .hold = 8, .settle = 8
static const tm_item wcwme_two[] = {PICK(0, 38, 159, 56, 0), PICK(0, 57, 159, 78, 1)};
static const tm_item wcwme_three[] = {PICK(0, 38, 159, 56, 0), PICK(0, 57, 159, 72, 1), PICK(0, 73, 159, 92, 2)};
static const tm_item wcwme_time[] = {PICK(0, 46, 159, 63, 0), PICK(0, 64, 159, 84, 1)};
static const tm_item wcwme_falls[] = {PICK(0, 56, 159, 72, 0), PICK(0, 73, 159, 88, 1), PICK(0, 89, 159, 108, 2)};
static const tm_item wcwme_pick[] = {PRESS(0, 0, 52, 143, GB_LEFT), PRESS(108, 0, 159, 143, GB_RIGHT), PRESS(53, 0, 107, 143, GB_START)};
static const tm_menu wcwme[] = {
    {.name = "title", WHEN1(0xDC71, 2), NO_CURSOR, .anywhere = GB_START, .hold = 8},
    {.name = "single or elimination", WCWME_LIST(3, 0xDC7F), ITEMS(wcwme_two)},
    {.name = "title belt", WCWME_LIST(4, 0xDC80), ITEMS(wcwme_three)},
    {.name = "time or falls", WCWME_LIST(5, 0xDC81), ITEMS(wcwme_time)},
    {.name = "minutes", WCWME_LIST(6, 0xDC82), ITEMS(wcwme_three)},
    {.name = "falls", WCWME_LIST(7, 0xDC83), ITEMS(wcwme_falls)},
    {.name = "wrestler", WHEN1(0xDC71, 12), NO_CURSOR, ITEMS(wcwme_pick), .hold = 8},
    {.name = "opponent", WHEN1(0xDC71, 8), NO_CURSOR, ITEMS(wcwme_pick), .hold = 8},
    {.name = "match card", WHEN1(0xDC71, 9), NO_CURSOR, .anywhere = GB_START, .hold = 8},
};

// WWF Raw (Game Boy). CED2-CED3 say which screen is up: CED3 = 33 the
// title, 21 the four setup lists (CED2: 14 kind of match, 66 rules, 121
// difficulty, 152 who picks the opponent), 07 the wrestler pick and the
// match after it (C6C6 = F8 only on the pick). The lists' cursor is a sprite
// (its Y at C100: a line's top + 16); the pick's is D422, across rows of four.
#define RAW_LIST(id) .when = {{0xCED3, 0xFF, 21, 0}, {0xCED2, 0xFF, id, 0}}, .nwhen = 2, .cursor = 0xC100, .mask = 0xFF, \
    .cursor2 = TM_NONE, .prev = GB_UP, .next = GB_DOWN, .confirm = GB_START, .hold = 8, .settle = 8
static const tm_item raw_kind[] = {PICK(0, 40, 159, 55, 58), PICK(0, 56, 159, 69, 74), PICK(0, 70, 159, 90, 88)};
static const tm_item raw_rules[] = {PICK(0, 40, 159, 55, 60), PICK(0, 56, 159, 69, 74), PICK(0, 70, 159, 90, 88)};
static const tm_item raw_level[] = {PICK(0, 38, 159, 55, 58), PICK(0, 56, 159, 69, 74), PICK(0, 70, 159, 90, 88)};
static const tm_item raw_who[] = {PICK(0, 44, 159, 63, 66), PICK(0, 64, 159, 84, 82)};
static const tm_item raw_pick[] = {
    {0, 38, 39, 77, 0, 0, 0}, {40, 38, 79, 77, 1, 0, 0}, {80, 38, 119, 77, 2, 0, 0}, {120, 38, 159, 77, 3, 0, 0},
    {0, 78, 39, 117, 0, 1, 0}, {40, 78, 79, 117, 1, 1, 0}, {80, 78, 119, 117, 2, 1, 0}, {120, 78, 159, 117, 3, 1, 0},
};
static const tm_menu raw[] = {
    {.name = "title", WHEN1(0xCED3, 33), NO_CURSOR, .anywhere = GB_START, .hold = 8},
    {.name = "kind of match", RAW_LIST(14), ITEMS(raw_kind)},
    {.name = "rules", RAW_LIST(66), ITEMS(raw_rules)},
    {.name = "difficulty", RAW_LIST(121), ITEMS(raw_level)},
    {.name = "opponent", RAW_LIST(152), ITEMS(raw_who)},
    {.name = "wrestler", .when = {{0xCED3, 0xFF, 7, 0}, {0xC6C6, 0xFF, 0xF8, 0}}, .nwhen = 2, .cursor = 0xD422, .mask = 0xFF,
     .cols = 4, .cursor2 = TM_NONE, .prev = GB_LEFT, .next = GB_RIGHT, .prev2 = GB_UP, .next2 = GB_DOWN, .confirm = GB_START,
     ITEMS(raw_pick), .hold = 8, .settle = 8},
};

// WWF King of the Ring (Game Boy). The screens are told apart by their tile
// maps (9800-): the logo on the title, the settings screen's two dividers
// (tile 46), "Player 1" over the wrestler pick. The settings cursor (C478)
// counts text rows: 2-5 the kind of match, 6-8 the difficulty; A ticks the
// row. The game reads the pad every sixth frame, so keys are held for 8.
static const tm_item kor_settings[] = {
    PICK(0, 38, 159, 53, 2), PICK(0, 54, 159, 69, 3), PICK(0, 70, 159, 85, 4), PICK(0, 86, 159, 99, 5),
    PICK(0, 101, 159, 117, 6), PICK(0, 118, 159, 133, 7), PICK(0, 134, 159, 143, 8),
    PRESS(0, 17, 159, 35, GB_START),  // the band under "Player vs. Computer": done
};
static const tm_item kor_pick[] = {
    PRESS(0, 0, 52, 143, GB_LEFT), PRESS(108, 0, 159, 143, GB_RIGHT), PRESS(53, 0, 107, 143, GB_A),
};
static const tm_menu kor[] = {
    {.name = "title", .when = {{0x9887, 0xFF, 0x01, 0}, {0x9888, 0xFF, 0x06, 0}}, .nwhen = 2, NO_CURSOR,
     .anywhere = GB_START, .hold = 8},
    {.name = "settings", .when = {{0x9880, 0xFF, 0x46, 0}, {0x9985, 0xFF, 0x46, 0}, {0x98A0, 0xFF, 0x47, 0}}, .nwhen = 3,
     .cursor = 0xC478, .mask = 0xFF, .cursor2 = TM_NONE, .prev = GB_UP, .next = GB_DOWN, .confirm = GB_A,
     ITEMS(kor_settings), .hold = 8, .settle = 6},
    {.name = "wrestler", .when = {{0x99E7, 0xFF, 0x1C, 0}, {0x9A04, 0xFF, 0x2E, 0}}, .nwhen = 2, NO_CURSOR,
     ITEMS(kor_pick), .hold = 8},
};

// American Tag-Team Wrestling (Amiga). The byte at 68D15 says which screen
// is up: 0 the title (once the game is in: its code word 3039 at 67582),
// 1 the card before each match, 2 and 3 a match. Both only want fire.
#define AMIGA_FIRE 0x10
static const tm_menu attw[] = {
    {.name = "title", .when = {{0x68D15, 0xFF, 0x00, 0}, {0x67582, 0xFF, 0x30, 0}, {0x67583, 0xFF, 0x39, 0}}, .nwhen = 3,
     NO_CURSOR, .anywhere = AMIGA_FIRE, .hold = 6},
    {.name = "card", WHEN1(0x68D15, 0x01), NO_CURSOR, .anywhere = AMIGA_FIRE, .hold = 6},
};

#define GAME(id, menus) {id, menus, (int)(sizeof menus / sizeof menus[0])}

const tm_game tm_games[] = {
    GAME("nes-64b710d2", prowres),
    GAME("nes-092b5371", muscle),
    GAME("sms-fbde42d3", spw),
    GAME("a78-bc23c57b", tmatch),
    GAME("nes-6c4a9735", wrestlemania),
    GAME("wwfsstar", wwfsstar),
    GAME("wwfsstarb", wwfsstar),
    GAME("pce-90ed6575", fpct),
    GAME("pce-e88987bb", fp2),
    GAME("wwfwfest", wwfwfest),
    GAME("wwfwfestu", wwfwfest),
    GAME("wwfwfestu1", wwfwfest),
    GAME("wwfwfestj", wwfwfest),
    GAME("c64-a51949f2", matwars),
    GAME("nes-0a1bcd91", superstar),
    GAME("nes-44bb1665", wcw),
    GAME("nes-138862c5", wmc),
    GAME("md-13795dca", cutie),
    GAME("md-24408c73", tpw),
    GAME("gb-5e4a61d3", hal),
    GAME("snes-db71bf4a", sfp),
    GAME("appoooh", appoooh),
    GAME("gb-adbc4e0a", wss),
    GAME("gb-a8a43013", tks),
    GAME("gb-8ece1c04", ws2),
    GAME("snes-17c027c4", swm),
    GAME("dos-6437810e", wm91),
    GAME("dos-94a19995", ert),
    GAME("snes-8fac5efd", sfp2),
    GAME("gb-7f0cd87c", kor),
    GAME("gb-1889552f", raw),
    GAME("gb-974e712b", wcwme),
    GAME("gb-119bcad5", jet),
    GAME("snes-f9206a29", rr),
    GAME("snes-8b477300", sb),
    GAME("snes-ec8e8a05", joshi),
    GAME("snes-1a13435c", sfps),
    GAME("snes-379645bd", fdp),
    GAME("snes-978dc1ca", sfp3),
    GAME("scd-c56daa35", ritc),
    GAME("snes-88b2da36", fmw),
    GAME("snes-e00fdc09", zen),
    GAME("snes-a5f59477", zen),
    GAME("amiga-f3aee190", attw),
    GAME("amiga-724dab4c", attw),
    GAME("pce-534e8808", fp3),
    GAME("nes-449e6557", scc),
    GAME("snes-5c869ca5", kdc),
};
const int tm_game_count = sizeof tm_games / sizeof tm_games[0];
