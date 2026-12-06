# PocketGen

An Android collection of wrestling games, from 1980s arcade and NES titles up to the 2K24 era, each
planned as a native port. PocketGen ships no game data: every game runs from files you provide from
your own copy.

## Status

The library lists 238 games, grouped by system, year or A–Z, with search and filters. Each game has
a page where you link your own file (ROM or disc image) or folder (PC install).

**Playable:**
- Appoooh (1984 arcade, Z80). Add your MAME `appoooh` ROM zip; files are matched by CRC.
- M.U.S.C.L.E. Tag Team Match (1985 NES, 6502). Add your `.nes` file; the US release and the
  Japanese Kinnikuman: Muscle Tag Match both work (any NROM / mapper 0 cartridge loads).
- Pro Wrestling (1986 NES, 6502). Add your `.nes` file. UxROM (mapper 2) cartridges load too:
  the recompiler tags code in the switchable bank with the bank number and re-checks the bank
  after any store that could switch it.
- WWF WrestleMania (1989 NES; AxROM, the European PAL release runs at 50 Hz), Superstar Pro
  Wrestling (1989 Famicom) and WCW World Championship Wrestling (1990 NES; both MMC3). MMC3's
  three 8 KB program slots are banked separately in the recompiler, and its scanline IRQs (like
  every NES interrupt) are checked before each instruction, exactly where the interpreter does.
- WWF Superstars (1989 arcade, 68000 + Z80). Add your MAME ROM zip: the European `wwfsstar` set or
  the bootleg `wwfsstarb`; files are matched by CRC. Both CPUs are recompiled: the 68000 core
  (`cpp/tools/gen_m68k.py` writes the interpreter and the recompiler's table from one set of
  instruction bodies) passes the 68000 SingleStepTests, and the sound Z80 drives a YM2151 (ymfm)
  and an OKI MSM6295. Punch, Kick, and Run (both buttons together).
- Fire Pro Wrestling Combination Tag (1989 PC Engine, HuC6280). Add your `.pce` HuCard file. The
  HuC6280 core (`cpp/tools/gen_h6280.py`, checked against the 65C02 SingleStepTests for the
  opcodes the two share) is recompiled per 8 KB memory page; the video chips are stepped one
  master clock at a time after MAME's HuC6270/HuC6260, and the PSG follows MAME's C6280.
- Sgt. Slaughter's Mat Wars (1989 C64). Add your `.d64` disk image. PocketGen provides the C64
  without Commodore's ROMs: the KERNAL routines the game uses (loading files from the disk image,
  interrupt entry and exit) are done by the host, and a public-domain font stands in for the
  character ROM. VIC-II, SID and both CIAs are written from public documentation; the 6510 core
  now does decimal mode (checked against the NMOS 6502 SingleStepTests). The game unpacks its code
  after loading it, so the code that runs never sits on the disk as-is: the first session runs on
  the interpreter and records the game's code pages (by content, on the phone only); later starts
  recompile those pages. Operands the game rewrites are read when the code runs.
- SEGA Pro Wrestling (1986 Master System, Z80). Add your `.sms` file. The Master System board
  (Sega mapper, mode 4 VDP, PSG, pads) is written from the SMS Power! documentation; any Sega
  mapper cartridge should load. Bank switches are memory writes, so recompiled code re-checks
  its bank after stores that could reach the mapper registers.
- Alex DeMeo's Title Match Pro Wrestling (1989 Atari 7800 version, 6502). Add your `.a78` file
  (header optional). The 7800 board (MARIA display lists, TIA sound, RIOT switches and timer) is
  written from public hardware documentation; unbanked cartridges up to 48 KB load.
- MicroLeague Wrestling (1989 DOS version, 8086). Add the game folder, or a zip of it (MLW2.EXE plus the
  DIBIASE and SAVAGE match folders). PocketGen provides the PC itself: an 8086 core (checked
  against the 8088 SingleStepTests), DOS and BIOS services done by the host, the timer,
  interrupt controller, keyboard, joystick, PC speaker and a Tandy 1000 display and sound chip.
  The program image is recompiled; code the game loads later runs on the interpreter. Match
  folders act as floppy disks: "F1 DISK" puts the next one in the drive.
  Played by tapping (`board/dos_touch.c`): numbered choices on text screens, the setup icons,
  and Hulk's move list (tap a move to do it); anywhere else is Return. KEYS shows the pad.
- WWF WrestleMania Challenge (1990 NES, 6502). Add your `.nes` file; runs on the NES board.
- HAL Wrestling (1990 Game Boy, SM83). Add your `.gb` file. The Game Boy board (LCD controller
  with mode timing and STAT interrupts, timer, APU, MBC1/3/5) and the SM83 core and recompiler
  (`tools/gen_sm83.py`, checked against the SM83 SingleStepTests) are written for PocketGen.
- Cutie Suzuki no Ringside Angel (1990 Mega Drive, 68000 + Z80). Add your cartridge (.md, .bin,
  .gen or .smd). The Mega Drive board (VDP with DMA and shadow/highlight, YM2612 via ymfm, PSG,
  pads) follows Charles MacDonald's notes and MAME's VDP; the Z80 sound program is interpreted.
- WWF WrestleFest (1991 arcade, 68000 + Z80). Add the MAME set `wwfwfest` (or `wwfwfestu`,
  `wwfwfestu1`, `wwfwfestj`) as a zip; the board follows MAME's ddragon3.cpp.
- Fire Pro Wrestling 2nd Bout (1991 PC Engine). Add your `.pce` file; runs on the PC Engine board.
- Super Fire Pro Wrestling (1991 Super Famicom, 65C816 + SPC700). Add your `.sfc` or `.smc` file.
  The Super Nintendo board is written for PocketGen from fullsnes and Anomie's notes: the 65C816
  core and recompiler (`tools/gen_w65.py`, checked against the 65816 SingleStepTests; code is keyed
  by its register widths, which are followed through REP and SEP), the three memory speeds, DMA
  and HDMA, timer IRQs and the joypad read; the PPU drawn a line at a time (modes 0-7, sprites,
  windows, colour maths, mosaic); and the sound unit, an SPC700 (checked against the SPC700
  SingleStepTests) with the S-DSP. The console's sound boot ROM isn't used: PocketGen has its own
  boot program that speaks the same upload protocol. The second pad is read too (Exhibition's
  2P picks), and OPTION has 2P CONTROL to let the computer play the other side.
- WWF Superstars (1991 Game Boy) and Shin Nippon Pro Wrestling: Toukon Sanjushi (1991 Game Boy).
  Add your `.gb` file; both run on the Game Boy board.
- WWF Super WrestleMania (1992 Super NES), Kinnikuman: Dirty Challenger (1992 Super Famicom) and
  Super Fire Pro Wrestling 2 (1992 Super Famicom). Add your `.sfc` or `.smc` file; they run on the
  Super Nintendo board, which now gives I/O and unmapped reads the same open-bus value whether the
  code is recompiled or interpreted.
- Thunder Pro Wrestling Retsuden (1992 Mega Drive). Add your cartridge; runs on the Mega Drive board.
- WWF Superstars 2 (1992 Game Boy). Add your `.gb` file.
- WWF WrestleMania: Steel Cage Challenge (1992 NES; MMC3, content id of the European release). Add
  your `.nes` file. When following every guessed bank for MMC3 code makes the program too large to
  compile quickly, the recompiler starts again without guessing and leaves the rest to the
  learned entry points.
- Fire Pro Wrestling 3: Legend Bout (1992 PC Engine). Add your `.pce` file.
- WWF WrestleMania (1991 DOS version). Add the game folder, or a zip of it (WWF.EXE with WWF.1 and
  WWF.2). The DOS board now has an EGA / VGA display (`board/vga.c`: the four planes with the
  graphics controller's write and read modes and latches, chain-4 and unchained 256-colour modes,
  the attribute palette and the DAC, line compare and panning), an AdLib (ymfm's OPL2) and a CPU
  clock set per game (this one runs at eight times the PC's 4.77 MHz). The program is
  PKLITE-packed, so it is recompiled as it unpacks: code is translated from memory once it has run,
  each translated instruction checks that its bytes are unchanged (a rewritten one goes back to
  the interpreter), and new code is recompiled every couple of seconds while it keeps appearing.
- WWF European Rampage Tour (1992 DOS version). Add the folder, or a zip of it, started by
  WWF.COM. It needs a 286: the CPU core has an 80286 real-mode model (`tools/gen_x86.py` writes it
  next to the 8088 one: the 186 instructions, ENTER / LEAVE, shifts by an immediate, shift counts
  masked to five bits, PUSH SP, the flags' top bits reading 0, INT 6 for undefined opcodes, SMSW),
  which the game's protection decryption depends on. DOS now does EXEC (WWF.COM starts WWF.EXE),
  with the child's environment and program path.
- American Tag-Team Wrestling (1992 Amiga version). Add the disk as an .adf file. A new Amiga 500
  board (`board/amiga.c`, PAL): the 68000 from the Mega Drive port; the OCS chips (copper,
  bitplanes with dual playfield, HAM and half-brite, sprites, the blitter with its line and fill
  modes, Paula's four voices and interrupts); both CIAs (timers, time of day, keyboard); and a
  floppy drive that turns the .adf's sectors into MFM tracks for the game's own trackloader. There is
  no Kickstart ROM: the boot block runs with a small stand-in for the Exec and trackdisk calls a
  boot block makes. The game loads its code from disk, so it is recompiled as it arrives: each
  translated instruction checks that its bytes are unchanged (the 68000 recompiler's new `guard`
  option), and new code is compiled in while playing, as on DOS.
- WWF Royal Rumble, Zen-Nippon Pro Wrestling, Onita Atsushi FMW, Super Fire Pro Wrestling III:
  Final Bout and Zen-Nippon Pro Wrestling Dash (1993, Super NES / Super Famicom; both Zen-Nippon
  games and Fire Pro III are HiROM) and WWF King of the Ring (1993, Game Boy), on the existing boards.
  Each was checked frame by frame against the interpreter into a match, and ships the entry points
  learned on the way (`assets/hints`).
- WWF Rage in the Cage (1993, Sega CD). Add the disc image: a zip of it, or its folder (the .cue
  with its .bin files); it is copied into the app once and read from there. A new Mega-CD board
  (`board/segacd.c`) plugs into the Mega Drive board's expansion port: the sub 68000 with its
  PRG-RAM, word RAM in 2M mode, the gate array's registers and interrupts, the graphics chip's
  stamp rotation and scaling, the RF5C164 PCM chip and CD audio. There is no BIOS ROM: the boot is
  done by the host (the IP goes to main RAM and starts past its security block, the SP to
  PRG-RAM), and the sub BIOS's entry points (`_CDBIOS`, `_BURAM`, the jump table at 5F00) are
  served by the host, with the drive delivering sectors at 75 a second. Both 68000s run code they
  load from the disc, so both are recompiled as their code arrives, with each translated
  instruction checking its bytes (word RAM writes from either CPU, the CDC's DMA and the graphics
  chip all count). Checked against the interpreter frame by frame through the menus into a match.
- WCW SuperBrawl Wrestling, Super Fire Pro Wrestling Special, Fire Pro Joshi: All-Star Dream Slam
  and Zen-Nippon Pro Wrestling: Fight da Pon! (1994, Super NES / Super Famicom) and WWF Raw,
  Zen-Nippon Pro Wrestling Jet and WCW: The Main Event (1994, Game Boy), on the existing boards,
  each checked against the interpreter frame by frame and shipping its learned entry points. Two
  Super NES fixes came with them: a timer IRQ set early in a line now fires there, before the
  line's refresh (Fire Pro Special's attract crashed when its raster IRQ ran into the NMI), and the
  hi-res modes with interlace draw their backgrounds at 448 lines (its option screens).

## Tap-to-pick menus

Matches are played on the pad and buttons; title screens, mode menus and wrestler selects can also
be tapped. `cpp/touch/menus.c` describes each game's menus: which RAM bytes say the menu is up,
where the game keeps its own cursor, and where each item sits on screen. A tap becomes the key
presses that walk that cursor to the item and pick it (`cpp/touch/tapmenu.c`), so the game sees
nothing it couldn't get from a pad. Covered: Pro Wrestling and M.U.S.C.L.E. (title, wrestlers),
SEGA Pro Wrestling (teams), Title Match (kind of match, wrestlers), WrestleMania (players and
mode, name entry, wrestlers), WWF Superstars (coin, start, wrestlers), Fire Pro Wrestling
Combination Tag (mode, players, wrestlers), Mat Wars (managers, by steering the pointer),
Superstar Pro Wrestling and WCW (mode, password question, wrestlers, finishers), WrestleMania
Challenge (game type, captain, team size, team-mate), HAL Wrestling (players, mode, wrestlers),
Cutie Suzuki (mode, the wrestler ring, match card), WrestleFest (coin, start, game, wrestlers),
Fire Pro 2nd Bout (modes, both wrestler picks, rules, match card) and Super Fire Pro Wrestling
(mode, single / tag, players, time and falls, lumberjack match, options, the wrestler and tag-team
grids for 1P and 2P, match card), Appoooh (coin, start, wrestlers), WWF Superstars on the Game Boy
(wrestler, falls, time limit, match card), Toukon Sanjushi (title, characters, speeches), WWF
Superstars 2 (the icon menus, both wrestler grids), Super WrestleMania (players, match, difficulty,
the scrolling wrestler grid), Thunder Pro Wrestling Retsuden (mode, players, the paged wrestler
grid, EXCITING's rules, round card), Kinnikuman (mode, characters, the story between bouts), Steel
Cage Challenge (every GAME SELECTION page, wrestlers, the announcer), Fire Pro Wrestling 3 (every
field of the settings screen, both wrestler picks, match card) and Super Fire Pro Wrestling 2 (mode
grid, match type, exhibition rules, wrestlers, match card), WrestleMania on DOS (the intro, menu,
the three wrestlers' bios, the TV before a match and its replies) and European Rampage Tour (menu,
controls, both team picks, the event centre), American Tag-Team Wrestling (the title and the
card before each match), King of the Ring (title, the settings list, the wrestler pick; its screens
are told apart by their tile maps), Royal Rumble (kind of match, players, rules, difficulty, who
picks the opponent, both wrestler picks, match card), Zen-Nippon Pro Wrestling and Zen-Nippon Dash
(title, modes, settings, the singles and team grids), FMW (intro, story or two players, the wrestler
grid, the versus screen) and Super Fire Pro Wrestling III (modes, single / tag / handicap, the rules
and NEXT, both picks from the scrolling wrestler list, which taps walk the short way round, match
card) and Rage in the Cage (the attract sequence, kind of match, players, difficulty, who picks
the opponent, both wrestler picks; its setup menus are told apart by what their routine leaves just
under the stack top), SuperBrawl (main menu, event, kind of match, the wrestler grid, the profile's
YES / NO, match card), Fire Pro Special (title, the mode carousel, one match or battle royal, One
Night Match's menu and option page, both picks from the scrolling lists), Fire Pro Joshi (the mode
cards, the pairing, the paged wrestler strip, match settings), Fight da Pon (title menus, the
scenario grid, the battle mode's wrestler picks), WWF Raw (title, the setup lists, the wrestler
grid), Zen-Nippon Jet (title, game and level, the wrestler grid) and The Main Event (title, kind of
match, title belt, time or falls, the wrestler picks, match card). A tap that lands while a game flickers
between screens waits up to half a second for the menu to come back.

`tests/probe` runs a game headless with scripted keys or taps (`TAPS`, `MENUS`, `KEYLOG`,
`PEEK`, `DUMP`) and was used to find each game's menu bytes.

## How a port runs

Recompiled code is made from the game's own code, so it can't ship in the APK. Instead the phone
builds it every time the game starts:

1. **Recompile.** `cpp/recomp/z80recomp.c`, `m6502recomp.c`, `x86recomp.c`, `m68krecomp.c` and `h6280recomp.c` walk the game's code from its reset
   and interrupt vectors (following jumps, calls and ROM banks) and write C with one labelled,
   constant-folded translation per instruction. Each translation is the interpreter's own
   statements for that opcode with the operands baked in (generated by
   `cpp/tools/gen_z80_snippets.py` / `gen_m6502_snippets.py`), so the two can't drift apart.
2. **Compile.** TinyCC, built into the app, compiles that C to arm64 in memory.
3. **Run.** The board code (`cpp/board/appoooh.c`, `cpp/board/nes.c`: video, sound, inputs)
   drives the native code a frame or a scanline at a time. Anything the walk couldn't see ahead of time (code in RAM, targets of
   computed jumps) drops to the interpreter for that instruction. Those entry points are saved and
   added to the next recompile, so coverage grows the more you play. `assets/hints/` holds such
   entry-point lists (addresses only, no game data) for known dumps, so they start fully native.

If the phone refuses to run generated code, the game still runs on the interpreter and the status
line says so.

## Game APKs

A ported game's page has **Make APK**. PocketGen copies its own APK, gives the copy the game's
package name (`com.hcode91.pocketgen.game.<id>`) and title by patching the binary manifest
(`apk/AxmlPatcher.kt`), adds the user's game file and the entry points learned so far under
`assets/game/`, signs it with APK Signature Scheme v2/v3 (apksig, key kept in the Android keystore
so rebuilt APKs install as updates) and hands it to Android's installer. The APK opens straight
into the game and recompiles it on the phone at launch.

Each game APK contains the user's own game file, so it is for their own devices only.

## Tests

- `tests/z80diff`: differential test. Recompiles random ROMs (with a banked window), compiles them
  with TinyCC and compares registers, flags, RAM, port writes and cycle counts against the
  unmodified reference Z80 core from thousands of random states. Also runs as an arm64 Android
  binary under qemu.
- `tests/appoooh`: runs a small hand-written program (not the game) on the Appoooh board through
  the native and interpreter paths and checks frames, audio and RAM match.
- `tests/m6502sst`: checks the 6502 interpreter against Tom Harte's SingleStepTests (every official
  opcode, including cycle counts).
- `tests/m6502diff`: the differential test for the 6502 recompiler.
- `app/src/test`: builds a game APK from a real PocketGen APK on the JVM
  (`PG_TEMPLATE_APK=... ./gradlew testDebugUnitTest`); check it with `apksigner verify`,
  `zipalign -c -P 16 4` and `aapt2 dump xmltree`.
- `tests/nes`: plays a `.nes` file headless with scripted input, compares native and interpreter
  frame by frame, learns entry points and writes snapshots. Needs your own ROM.
- `tests/sms`: the same for `.sms` files (video, audio, RAM and VRAM compared every frame).
- `tests/a78`: the same for `.a78` files.
- `tests/x86sst`: runs the 8088 SingleStepTests (v2) against the 8086 core
  (`convert.py <suite>/v2 tests.bin 300`, then `sst tests.bin`).
- `tests/dos`: plays a zipped-and-unpacked DOS game headless, native vs interpreter (`KEYS=` key
  scripts, `SPEED=`, `CPU286=`, `DYN=` for dynamic code); `dprobe` runs one on the interpreter with
  keys, taps and menus, snapshots, memory dumps, the services it calls and an instruction trace.
- `tests/amiga`: `aprobe` boots an .adf headless (`DYN=` recompiled, `INPUTS=`, `TAPS=` and
  `MENUS=`, snapshots, chip RAM dumps, `WATCH=` a byte, frame hashes to compare against the
  interpreter, the boot environment's log and an instruction trace).
- `tests/segacd`: `cprobe` boots a .cue headless (`DYN=` recompiled, `SCRIPT=`, `TAPS=` and `MENUS=`,
  snapshots, RAM and video RAM dumps, frame hashes to compare against the interpreter, `HINTSOUT=`).
- `tests/md`, `tests/gb`, `tests/wwfwfest`, `tests/snes`: the same frame-by-frame native vs
  interpreter runs for the Mega Drive, Game Boy, WrestleFest and Super Nintendo boards
  (these, `tests/nes` and `tests/pce` take `SCRIPT=` key scripts and `LEARNED=` entry points; the
  shipped hints in `assets/hints` came from runs that play through the menus into a match).
- `tests/sm83sst`, `tests/w65sst`, `tests/spcsst`: the SM83, 65816 and SPC700 SingleStepTests
  against their interpreters (`convert.py <suite> tests.bin`, then `sst tests.bin`; the 65816 and
  SPC700 converters read the suites straight from git).

## How games are labelled

| Port type | Meaning |
| --- | --- |
| Recomp port | Planned native recompiled port, built from the user's own files |
| Already on Android | Shipped on Android originally |
| Java/BREW runtime | Feature-phone game; needs a Java ME / BREW runtime |
| iOS runtime | iOS-only; needs an iOS userland runtime |
| Needs server | Online-only; needs a replacement server as well as the files |
| Past cutoff | Newer than the 2K24-era cutoff; kept on the list for now |

The catalogue lives in `app/src/main/assets/games.json`.

## Building

GitHub Actions builds a debug APK on every push to `main` (artifact `PocketGen-debug`).
Locally: `./gradlew assembleDebug` (needs NDK 27.2 and CMake 3.22.1; arm64 only).

The debug build is signed with the fixed key in `keystore/` so new builds install over old ones.
It is a throwaway debug key, not a release key.

## Legal

PocketGen contains no copyrighted game code or assets; see THIRD_PARTY.md for the open-source code it uses. Game names are used only to identify the
games that the user's own files belong to; all trademarks belong to their owners.
