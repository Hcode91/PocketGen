#!/bin/sh
# Builds the host Game Boy runner. TCC_DIR: a built TinyCC source tree.
set -e
cd "$(dirname "$0")"
: "${TCC_DIR:?set TCC_DIR}"
CPP=../../app/src/main/cpp
mkdir -p build
python3 -I - "$CPP/sm83/sm83rt.h" build/rt_text.c <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write("const char pg_sm83rt_text[] = {%s,0};\n" % ",".join(str(b) for b in data))
PY
cc -O2 -std=c99 -Wall -Wno-unused-function -I"$TCC_DIR" -o build/run run.c build/rt_text.c \
  $CPP/board/gb.c $CPP/sm83/sm83.c $CPP/recomp/sm83recomp.c $CPP/recomp/native.c \
  "$TCC_DIR/libtcc.a" -ldl -lpthread -lm
