#!/bin/sh
# Host smoke test for the Appoooh board. TCC_DIR: a built TinyCC source tree.
set -e
cd "$(dirname "$0")"
: "${TCC_DIR:?set TCC_DIR}"
CPP=../../app/src/main/cpp
mkdir -p build
python3 -I - "$CPP/z80/z80rt.h" build/z80rt_text.c <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
body = ",".join(str(b) for b in data)
open(sys.argv[2], 'w').write("const char pg_z80rt_text[] = {%s,0};\n" % body)
PY
cc -O2 -std=c99 -Wall -I"$TCC_DIR" -o build/smoke smoke.c build/z80rt_text.c \
  $CPP/board/appoooh.c $CPP/board/sn76489.c $CPP/board/msm5205.c \
  $CPP/recomp/z80recomp.c $CPP/recomp/z80native.c $CPP/recomp/native.c $CPP/z80/z80.c \
  "$TCC_DIR/libtcc.a" -ldl -lpthread -lm
./build/smoke
