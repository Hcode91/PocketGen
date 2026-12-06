cmake_minimum_required(VERSION 3.22.1)
project(pocketgen C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_CXX_STANDARD 14)

# The CPU runtime headers, embedded so recompiled code can be built on the phone.
function(embed_text header symbol out)
  file(READ ${CMAKE_CURRENT_SOURCE_DIR}/${header} HEXDATA HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," BYTES ${HEXDATA})
  file(WRITE ${out} "const char ${symbol}[] = {${BYTES}0x00};\n")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${header})
endfunction()
embed_text(z80/z80rt.h pg_z80rt_text ${CMAKE_CURRENT_BINARY_DIR}/z80rt_text.c)
embed_text(m6502/m6502rt.h pg_m6502rt_text ${CMAKE_CURRENT_BINARY_DIR}/m6502rt_text.c)
embed_text(x86/x86rt.h pg_x86rt_text ${CMAKE_CURRENT_BINARY_DIR}/x86rt_text.c)
embed_text(m68k/m68krt.h pg_m68krt_text ${CMAKE_CURRENT_BINARY_DIR}/m68krt_text.c)
embed_text(h6280/h6280rt.h pg_h6280rt_text ${CMAKE_CURRENT_BINARY_DIR}/h6280rt_text.c)
embed_text(sm83/sm83rt.h pg_sm83rt_text ${CMAKE_CURRENT_BINARY_DIR}/sm83rt_text.c)
embed_text(w65816/w65rt.h pg_w65rt_text ${CMAKE_CURRENT_BINARY_DIR}/w65rt_text.c)

# TinyCC (LGPL-2.1), built as an in-memory arm64 compiler.
add_library(tcc STATIC third_party/tinycc/libtcc.c)
target_include_directories(tcc PUBLIC third_party/tinycc)
target_compile_definitions(tcc PRIVATE ONE_SOURCE=1)
target_compile_options(tcc PRIVATE -w -O2)

add_library(pocketgen SHARED
    jni_appoooh.c
    jni_nes.c
    jni_sms.c
    jni_a78.c
    jni_dos.c
    z80/z80.c
    m6502/m6502.c
    recomp/native.c
    recomp/z80recomp.c
    recomp/z80native.c
    recomp/m6502recomp.c
    board/appoooh.c
    board/sn76489.c
    board/msm5205.c
    board/nes.c
    board/sms.c
    board/a78.c
    board/dos.c board/vga.c board/opl2.cpp
    third_party/ymfm/ymfm_opl.cpp
    third_party/ymfm/ymfm_pcm.cpp
    board/dos_touch.c
    x86/x86.c
    recomp/x86recomp.c
    board/nes_apu.c
    jni_wwfsstar.c
    m68k/m68k.c
    recomp/m68krecomp.c
    board/wwfsstar.c
    board/okim6295.c
    board/ym2151.cpp
    third_party/ymfm/ymfm_opm.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/m68krt_text.c
    jni_pce.c
    jni_md.c
    jni_wwfwfest.c
    board/wwfwfest.c
    jni_gb.c
    board/gb.c
    sm83/sm83.c
    recomp/sm83recomp.c
    ${CMAKE_CURRENT_BINARY_DIR}/sm83rt_text.c
    jni_snes.c
    board/snes.c
    board/snes_ppu.c
    board/snes_dsp.c
    board/spc700.c
    w65816/w65.c
    recomp/w65recomp.c
    ${CMAKE_CURRENT_BINARY_DIR}/w65rt_text.c
    board/md.c
    board/ym2612.cpp
    third_party/ymfm/ymfm_opn.cpp
    third_party/ymfm/ymfm_adpcm.cpp
    third_party/ymfm/ymfm_ssg.cpp
    jni_c64.c
    jni_amiga.c
    jni_segacd.c
    touch/tapmenu.c
    touch/menus.c
    board/c64.c board/amiga.c board/segacd.c
    h6280/h6280.c
    recomp/h6280recomp.c
    board/pce.c
    ${CMAKE_CURRENT_BINARY_DIR}/h6280rt_text.c
    ${CMAKE_CURRENT_BINARY_DIR}/z80rt_text.c
    ${CMAKE_CURRENT_BINARY_DIR}/m6502rt_text.c
    ${CMAKE_CURRENT_BINARY_DIR}/x86rt_text.c)
target_compile_options(pocketgen PRIVATE -O2 -Wall)
set_source_files_properties(third_party/ymfm/ymfm_opm.cpp third_party/ymfm/ymfm_opn.cpp
    third_party/ymfm/ymfm_adpcm.cpp third_party/ymfm/ymfm_ssg.cpp third_party/ymfm/ymfm_opl.cpp
    third_party/ymfm/ymfm_pcm.cpp PROPERTIES COMPILE_OPTIONS "-w")
target_link_libraries(pocketgen tcc log m)
