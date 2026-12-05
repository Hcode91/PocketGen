#!/bin/sh
# Builds the host SNES runner. TCC_DIR: a built TinyCC source tree.
set -e
cd "$(dirname "$0")"
: "${TCC_DIR:?set TCC_DIR}"
CPP=../../app/src/main/cpp
mkdir -p build
python3 -I - "$CPP/w65816/w65rt.h" build/rt_text.c <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write("const char pg_w65rt_text[] = {%s,0};\n" % ",".join(str(b) for b in data))
PY
cc -O2 -std=c99 -Wall -Wno-unused-function -I"$TCC_DIR" -o build/run run.c build/rt_text.c \
  $CPP/board/snes.c $CPP/board/snes_ppu.c $CPP/board/snes_dsp.c $CPP/board/spc700.c $CPP/w65816/w65.c $CPP/recomp/w65recomp.c $CPP/recomp/native.c \
  "$TCC_DIR/libtcc.a" -ldl -lpthread -lm
