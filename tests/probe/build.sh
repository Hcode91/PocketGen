#!/bin/sh
# Builds probe-<board> for each board (interpreter only; no TinyCC needed).
set -e
cd "$(dirname "$0")"
C=../../app/src/main/cpp
mkdir -p build
T="$C/touch/tapmenu.c $C/touch/menus.c"
F="-O2 -std=c99 -w -DPG_NO_NATIVE"
NAT="$C/recomp/native.c"
cc $F -DB_NES -o build/probe-nes probe.c $T $C/board/nes.c $C/board/nes_apu.c $C/m6502/m6502.c $C/recomp/m6502recomp.c stub_native.c -lm
cc $F -DB_SMS -o build/probe-sms probe.c $T $C/board/sms.c $C/board/sn76489.c $C/z80/z80.c $C/recomp/z80recomp.c stub_native.c -lm
cc $F -DB_A78 -o build/probe-a78 probe.c $T $C/board/a78.c $C/m6502/m6502.c $C/recomp/m6502recomp.c stub_native.c -lm
cc $F -DB_PCE -o build/probe-pce probe.c $T $C/board/pce.c $C/h6280/h6280.c $C/recomp/h6280recomp.c stub_native.c -lm
cc $F -DB_C64 -o build/probe-c64 probe.c $T $C/board/c64.c $C/m6502/m6502.c $C/recomp/m6502recomp.c stub_native.c -lm
c++ -O2 -std=c++14 -w -c $C/board/ym2151.cpp -o build/ym2151.o
c++ -O2 -std=c++14 -w -c $C/third_party/ymfm/ymfm_opm.cpp -o build/ymfm_opm.o
cc $F -DB_WWF -o build/probe-wwf probe.c wwf_load.c $T $C/board/wwfsstar.c $C/board/okim6295.c $C/m68k/m68k.c $C/recomp/m68krecomp.c \
  $C/z80/z80.c $C/recomp/z80recomp.c stub_native.c build/ym2151.o build/ymfm_opm.o -lm -lstdc++
for f in ymfm_opn ymfm_adpcm ymfm_ssg; do [ build/$f.o -nt $C/third_party/ymfm/$f.cpp ] || c++ -O2 -std=c++14 -w -c $C/third_party/ymfm/$f.cpp -o build/$f.o; done
c++ -O2 -std=c++14 -w -c $C/board/ym2612.cpp -o build/ym2612.o
cc $F -DB_MD -o build/probe-md probe.c $T $C/board/md.c $C/board/sn76489.c $C/m68k/m68k.c $C/recomp/m68krecomp.c $C/z80/z80.c \
  stub_native.c build/ym2612.o build/ymfm_opn.o build/ymfm_adpcm.o build/ymfm_ssg.o -lm -lstdc++
cc $F -DB_GB -o build/probe-gb probe.c $T $C/board/gb.c $C/sm83/sm83.c $C/recomp/sm83recomp.c stub_native.c -lm
cc $F -DB_WF -o build/probe-wf probe.c ../wwfwfest/load.c $T $C/board/wwfwfest.c $C/board/okim6295.c $C/m68k/m68k.c $C/recomp/m68krecomp.c \
  $C/z80/z80.c $C/recomp/z80recomp.c stub_native.c build/ym2151.o build/ymfm_opm.o -lm -lstdc++
cc $F -DB_SNES -o build/probe-snes probe.c $T $C/board/snes.c $C/board/snes_ppu.c $C/board/snes_dsp.c $C/board/spc700.c $C/w65816/w65.c \
  $C/recomp/w65recomp.c stub_native.c -lm
cc $F -DB_APP -o build/probe-app probe.c app_load.c $T $C/board/appoooh.c $C/board/sn76489.c $C/board/msm5205.c $C/z80/z80.c \
  $C/recomp/z80recomp.c stub_native.c -lm
