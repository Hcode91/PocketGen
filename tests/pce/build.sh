#!/bin/sh
# Builds the host PC Engine runner. TCC_DIR: a built TinyCC source tree.
set -e
cd "$(dirname "$0")"
: "${TCC_DIR:?set TCC_DIR}"
CPP=../../app/src/main/cpp
mkdir -p build
python3 -I - "$CPP/h6280/h6280rt.h" build/rt_text.c <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write("const char pg_h6280rt_text[] = {%s,0};\n" % ",".join(str(b) for b in data))
PY
cc -O2 -std=c99 -Wall -Wno-unused-function -I"$TCC_DIR" -o build/run run.c build/rt_text.c \
  $CPP/board/pce.c $CPP/h6280/h6280.c $CPP/recomp/h6280recomp.c $CPP/recomp/native.c \
  "$TCC_DIR/libtcc.a" -ldl -lpthread -lm
