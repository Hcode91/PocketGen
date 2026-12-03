#!/bin/sh
# Builds and runs the Z80 recompiler differential test on a Linux host.
#   TCC_DIR: a built TinyCC source tree (libtcc.a, libtcc1.a, libtcc.h)
#   REF_DIR: a checkout of superzazu/z80 (the unmodified reference core)
set -e
cd "$(dirname "$0")"
: "${TCC_DIR:?set TCC_DIR}" "${REF_DIR:?set REF_DIR}"
CPP=../../app/src/main/cpp
REN="-Dz80_init=ref_z80_init -Dz80_step=ref_z80_step -Dz80_gen_nmi=ref_z80_gen_nmi -Dz80_gen_int=ref_z80_gen_int -Dz80_debug_output=ref_z80_debug_output"
mkdir -p build
cc -O2 -std=c99 -w $REN -I"$REF_DIR" -c "$REF_DIR/z80.c" -o build/ref_z80.o
cc -O2 -std=c99 -Wall $REN -I"$REF_DIR" -c oracle.c -o build/oracle.o
cc -O2 -std=c99 -Wall -c $CPP/z80/z80.c -o build/z80.o
cc -O2 -std=c99 -Wall -c $CPP/recomp/z80recomp.c -o build/z80recomp.o
cc -O2 -std=c99 -Wall -I"$TCC_DIR" -DTCC_LIB_DIR="\"$TCC_DIR\"" -c difftest.c -o build/difftest.o
cc -o build/difftest build/difftest.o build/oracle.o build/ref_z80.o build/z80.o build/z80recomp.o "$TCC_DIR/libtcc.a" -ldl -lpthread -lm
./build/difftest $CPP/z80/z80rt.h "${ROMS:-20}" "${STATES:-200}" "${SEED:-1}"
