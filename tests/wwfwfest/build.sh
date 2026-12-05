#!/bin/sh
# Builds the host WWF WrestleFest runner. TCC_DIR: a built TinyCC source tree.
set -e
cd "$(dirname "$0")"
: "${TCC_DIR:?set TCC_DIR}"
CPP=../../app/src/main/cpp
mkdir -p build
python3 -I - "$CPP/z80/z80rt.h" "$CPP/m68k/m68krt.h" build/rt_text.c <<'PY'
import sys
z = open(sys.argv[1], 'rb').read(); m = open(sys.argv[2], 'rb').read()
open(sys.argv[3], 'w').write("const char pg_z80rt_text[] = {%s,0};\nconst char pg_m68krt_text[] = {%s,0};\nconst char pg_m6502rt_text[] = {0};\n"
    % (",".join(str(b) for b in z), ",".join(str(b) for b in m)))
PY
for f in $CPP/board/ym2151.cpp; do c++ -O2 -std=c++14 -c $f -o build/ym2151.o; done
c++ -O2 -std=c++14 -w -c $CPP/third_party/ymfm/ymfm_opm.cpp -o build/ymfm_opm.o
cc -O2 -std=c99 -Wall -Wno-unused-function -I"$TCC_DIR" -o build/run run.c load.c build/rt_text.c build/ym2151.o build/ymfm_opm.o \
  $CPP/board/wwfwfest.c $CPP/board/okim6295.c $CPP/m68k/m68k.c $CPP/recomp/m68krecomp.c \
  $CPP/z80/z80.c $CPP/recomp/z80recomp.c $CPP/recomp/z80native.c $CPP/recomp/native.c \
  "$TCC_DIR/libtcc.a" -ldl -lpthread -lm -lstdc++
