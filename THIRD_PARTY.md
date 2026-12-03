# Third-party code

| Component | Where | Licence | Notes |
| --- | --- | --- | --- |
| superzazu/z80 | `app/src/main/cpp/z80/` | MIT (`LICENSE.superzazu-z80`) | Z80 core. Split into a shared runtime header and the interpreter; flags made plain bytes. |
| TinyCC | `app/src/main/cpp/third_party/tinycc/` | LGPL-2.1 (`COPYING`) | On-device C compiler for recompiled code. Unmodified sources; `config.h` is ours. Upstream commit in `UPSTREAM_COMMIT`. |
| font8x8 (Daniel Hepper, from Marcel Sondaar's public domain VGA fonts) | `app/src/main/cpp/third_party/font8x8/` | Public domain (`README`) | 8x8 characters for DOS text screens. |
| NESdev wiki | `app/src/main/cpp/board/nes*.c` | (documentation) | The NES PPU and APU were written for PocketGen from the wiki's hardware documentation. |
| MAME (appoooh, sn76496, msm5205) | `app/src/main/cpp/board/` | BSD-3-Clause | Hardware behaviour of the Appoooh board and its sound chips was reimplemented from these drivers. |

TinyCC is linked into `libpocketgen.so`. The complete source of PocketGen, TinyCC included, is in this
repository, so the library can be rebuilt with a modified TinyCC.
