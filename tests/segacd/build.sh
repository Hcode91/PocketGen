#!/bin/sh
# Builds the host Mega-CD probe. TCC_DIR: a built TinyCC source tree.
set -e
cd "$(dirname "$0")"
: "${TCC_DIR:?set TCC_DIR}"
CPP=../../app/src/main/cpp
mkdir -p build
python3 -I - "$CPP/m68k/m68krt.h" build/rt_text.c <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write("const char pg_m68krt_text[] = {%s,0};\n" % ",".join(str(b) for b in data))
PY
for f in ym2612; do [ build/$f.o -nt $CPP/board/$f.cpp ] || c++ -O2 -std=c++14 -w -c $CPP/board/$f.cpp -o build/$f.o; done
for f in ymfm_opn ymfm_adpcm ymfm_ssg; do [ build/$f.o -nt $CPP/third_party/ymfm/$f.cpp ] || c++ -O2 -std=c++14 -w -c $CPP/third_party/ymfm/$f.cpp -o build/$f.o; done
cc -O2 -std=gnu99 -Wall -Wno-unused-function -I"$TCC_DIR" -o build/cprobe cprobe.c build/rt_text.c \
  $CPP/board/segacd.c $CPP/board/md.c $CPP/board/sn76489.c $CPP/m68k/m68k.c $CPP/recomp/m68krecomp.c $CPP/z80/z80.c \
  $CPP/recomp/native.c $CPP/touch/tapmenu.c $CPP/touch/menus.c \
  build/ym2612.o build/ymfm_opn.o build/ymfm_adpcm.o build/ymfm_ssg.o "$TCC_DIR/libtcc.a" -ldl -lpthread -lm -lstdc++
