cmake_minimum_required(VERSION 3.22.1)
project(pocketgen C)

set(CMAKE_C_STANDARD 99)

# The text of z80rt.h, embedded so recompiled code can be built on the phone.
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/z80/z80rt.h Z80RT_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," Z80RT_BYTES ${Z80RT_HEX})
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/z80rt_text.c
     "const char pg_z80rt_text[] = {${Z80RT_BYTES}0x00};\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/z80/z80rt.h)

# TinyCC (LGPL-2.1), built as an in-memory arm64 compiler.
add_library(tcc STATIC third_party/tinycc/libtcc.c)
target_include_directories(tcc PUBLIC third_party/tinycc)
target_compile_definitions(tcc PRIVATE ONE_SOURCE=1)
target_compile_options(tcc PRIVATE -w -O2)

add_library(pocketgen SHARED
    jni_appoooh.c
    z80/z80.c
    recomp/z80recomp.c
    recomp/z80native.c
    board/appoooh.c
    board/sn76489.c
    board/msm5205.c
    ${CMAKE_CURRENT_BINARY_DIR}/z80rt_text.c)
target_compile_options(pocketgen PRIVATE -O2 -Wall)
target_link_libraries(pocketgen tcc log m)
