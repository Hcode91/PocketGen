# Third-party code

| Component | Where | Licence | Notes |
| --- | --- | --- | --- |
| superzazu/z80 | `app/src/main/cpp/z80/` | MIT (`LICENSE.superzazu-z80`) | Z80 core. Split into a shared runtime header and the interpreter; flags made plain bytes. |
| TinyCC | `app/src/main/cpp/third_party/tinycc/` | LGPL-2.1 (`COPYING`) | On-device C compiler for recompiled code. Unmodified sources; `config.h` is ours. Upstream commit in `UPSTREAM_COMMIT`. |
| MAME (appoooh, sn76496, msm5205) | `app/src/main/cpp/board/` | BSD-3-Clause | Hardware behaviour of the Appoooh board and its sound chips was reimplemented from these drivers. |

TinyCC is linked into `libpocketgen.so`. The complete source of PocketGen, TinyCC included, is in this
repository, so the library can be rebuilt with a modified TinyCC.
