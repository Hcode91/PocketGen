# Third-party code

| Component | Where | Licence | Notes |
| --- | --- | --- | --- |
| superzazu/z80 | `app/src/main/cpp/z80/` | MIT (`LICENSE.superzazu-z80`) | Z80 core. Split into a shared runtime header and the interpreter; flags made plain bytes. |
| TinyCC | `app/src/main/cpp/third_party/tinycc/` | LGPL-2.1 (`COPYING`) | On-device C compiler for recompiled code. Unmodified sources; `config.h` is ours. Upstream commit in `UPSTREAM_COMMIT`. |
| ymfm (Aaron Giles) | `app/src/main/cpp/third_party/ymfm/` | BSD-3-Clause (`LICENSE`) | YM2151 sound chip for WWF Superstars. Unmodified OPM sources. |
| font8x8 (Daniel Hepper, from Marcel Sondaar's public domain VGA fonts) | `app/src/main/cpp/third_party/font8x8/` | Public domain (`README`) | 8x8 characters for DOS text screens. |
| NESdev wiki | `app/src/main/cpp/board/nes*.c` | (documentation) | The NES PPU and APU were written for PocketGen from the wiki's hardware documentation. |
| MAME (appoooh, sn76496, msm5205) | `app/src/main/cpp/board/` | BSD-3-Clause | Hardware behaviour of the Appoooh board and its sound chips was reimplemented from these drivers. |
| MAME (wwfsstar) | `app/src/main/cpp/board/wwfsstar.c` | BSD-3-Clause | Memory map, video layout and interrupt timing of the WWF Superstars board. |
| MAME (h6280, huc6270, huc6260, c6280, pce_slot) | `app/src/main/cpp/h6280/`, `board/pce.c` | BSD-3-Clause | HuC6280 instruction behaviour and timing, the PC Engine video chips, PSG and HuCard mirroring. |
| SingleStepTests 65x02 (6502, rockwell65c02) | `tests/h6280sst/` and ad hoc checks (not shipped) | MIT | 6502 decimal mode and the 65C02 opcodes the HuC6280 shares. |
| SingleStepTests 680x0 | `tests/m68ksst/` (not shipped) | MIT | Test vectors the 68000 core is checked against. |

TinyCC is linked into `libpocketgen.so`. The complete source of PocketGen, TinyCC included, is in this
repository, so the library can be rebuilt with a modified TinyCC.
