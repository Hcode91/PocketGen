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
Y=$CPP/third_party/ymfm
if [ ! -f build/ymfm.a ] || [ $Y/ymfm_opl.cpp -nt build/ymfm.a ]; then
  for f in opl pcm adpcm; do c++ -O2 -std=c++17 -w -c -o build/ymfm_$f.o $Y/ymfm_$f.cpp; done
  ar rcs build/ymfm.a build/ymfm_opl.o build/ymfm_pcm.o build/ymfm_adpcm.o
fi
c++ -O2 -std=c++17 -Wall -c -o build/opl2.o $CPP/board/opl2.cpp
for t in run dprobe; do
  cc -O2 -std=c99 -Wall -Wno-format-truncation -I"$TCC_DIR" -c $t.c -o build/$t.o
done
SRC="$CPP/touch/tapmenu.c $CPP/touch/menus.c $CPP/board/dos.c $CPP/board/vga.c $CPP/board/dos_touch.c $CPP/board/sn76489.c $CPP/x86/x86.c $CPP/recomp/x86recomp.c $CPP/recomp/native.c"
mkdir -p build/obj
for f in $SRC build/rt_text.c; do cc -O2 -std=c99 -Wall -Wno-format-truncation -I"$TCC_DIR" -c "$f" -o build/obj/$(basename "$f" .c).o; done
for t in run dprobe; do
  c++ -o build/$t build/$t.o build/obj/*.o build/opl2.o build/ymfm.a "$TCC_DIR/libtcc.a" -ldl -lpthread -lm
done
