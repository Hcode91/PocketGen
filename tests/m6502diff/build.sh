#!/bin/sh
# Builds and runs the 6502 recompiler differential test on a Linux host.
#   TCC_DIR: a built TinyCC source tree (libtcc.a, libtcc.h)
set -e
cd "$(dirname "$0")"
: "${TCC_DIR:?set TCC_DIR}"
CPP=../../app/src/main/cpp
mkdir -p build
python3 -I - "$CPP/m6502/m6502rt.h" build/rt_text.c <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write("const char pg_m6502rt_text[] = {%s,0};\nconst char pg_z80rt_text[] = {0};\n" % ",".join(str(b) for b in data))
PY
cc -O2 -std=c99 -Wall -I"$TCC_DIR" -o build/difftest difftest.c build/rt_text.c \
  $CPP/m6502/m6502.c $CPP/recomp/m6502recomp.c $CPP/recomp/native.c "$TCC_DIR/libtcc.a" -ldl -lpthread -lm
./build/difftest "${ROMS:-20}" "${STATES:-300}" "${SEED:-1}"
