#!/bin/sh
# Builds the host Amiga runners. TCC_DIR: a built TinyCC source tree.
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
for t in run aprobe; do
  [ -f $t.c ] || continue
  cc -O2 -std=c99 -Wall -Wno-unused-function -I"$TCC_DIR" -o build/$t $t.c build/rt_text.c \
    $CPP/board/amiga.c $CPP/m68k/m68k.c $CPP/recomp/m68krecomp.c $CPP/recomp/native.c $CPP/touch/tapmenu.c $CPP/touch/menus.c \
    "$TCC_DIR/libtcc.a" -ldl -lpthread -lm
done
