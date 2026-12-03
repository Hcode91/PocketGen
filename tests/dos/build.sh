#!/bin/sh
# Builds the host DOS runner. TCC_DIR: a built TinyCC source tree.
set -e
cd "$(dirname "$0")"
: "${TCC_DIR:?set TCC_DIR}"
CPP=../../app/src/main/cpp
mkdir -p build
python3 -I - "$CPP/x86/x86rt.h" build/rt_text.c <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write("const char pg_x86rt_text[] = {%s,0};\nconst char pg_z80rt_text[] = {0};\nconst char pg_m6502rt_text[] = {0};\n" % ",".join(str(b) for b in data))
PY
cc -O2 -std=c99 -Wall -I"$TCC_DIR" -o build/run run.c build/rt_text.c \
  $CPP/board/dos.c $CPP/board/dos_touch.c $CPP/board/sn76489.c $CPP/x86/x86.c $CPP/recomp/x86recomp.c $CPP/recomp/native.c \
  "$TCC_DIR/libtcc.a" -ldl -lpthread -lm
