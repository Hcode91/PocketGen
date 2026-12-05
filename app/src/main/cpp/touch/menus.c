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
    GAME("gb-5e4a61d3", hal),
    GAME("snes-db71bf4a", sfp),
    GAME("appoooh", appoooh),
};
const int tm_game_count = sizeof tm_games / sizeof tm_games[0];
