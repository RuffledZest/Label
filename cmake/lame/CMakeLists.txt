# LAME 3.100 (LGPL), the MP3 encoder, built as a shared library that ships next to Label.
# Tracktion loads it at runtime by name (TRACKTION_ENABLE_LIBLAME, LibLameEncoderAudioFormat), so
# nothing links against it: users can swap in their own build, which is what the LGPL asks of a
# program that uses a library. LAME has no official git repository, so the release tarball is
# fetched at configure time and checked against its published SHA-256.
include(FetchContent)

FetchContent_Declare(lame
    URL "https://downloads.sourceforge.net/project/lame/lame/3.100/lame-3.100.tar.gz"
    URL_HASH SHA256=ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(lame)

set(lame_src "${lame_SOURCE_DIR}/libmp3lame")
# For label_ship_lame, which runs from other directories.
set(LABEL_LAME_LICENCE "${lame_SOURCE_DIR}/COPYING" CACHE INTERNAL "")

# LAME's configure script writes config.h; this is the part of it the encoder needs, the same on
# every platform (fixed-size types from <stdint.h>).
set(lame_xmm OFF)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64|x64")
    set(lame_xmm ON)
endif()

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/config.h" [=[
#pragma once
#include <stdint.h>
#define STDC_HEADERS 1
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STRCHR 1
#define HAVE_MEMCPY 1
#define PROTOTYPES 1
#define USE_FAST_LOG 1
#define PACKAGE "lame"
#define LAME_LIBRARY_BUILD 1
typedef float ieee754_float32_t;
typedef double ieee754_float64_t;
typedef long double ieee854_float80_t;
typedef float float32_t;
typedef double float64_t;
]=])

if(lame_xmm)
    file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/config.h" "#define HAVE_XMMINTRIN_H 1\n")
endif()

add_library(label_lame SHARED
    ${lame_src}/bitstream.c
    ${lame_src}/encoder.c
    ${lame_src}/fft.c
    ${lame_src}/gain_analysis.c
    ${lame_src}/id3tag.c
    ${lame_src}/lame.c
    ${lame_src}/newmdct.c
    ${lame_src}/presets.c
    ${lame_src}/psymodel.c
    ${lame_src}/quantize.c
    ${lame_src}/quantize_pvt.c
    ${lame_src}/reservoir.c
    ${lame_src}/set_get.c
    ${lame_src}/tables.c
    ${lame_src}/takehiro.c
    ${lame_src}/util.c
    ${lame_src}/vbrquantize.c
    ${lame_src}/VbrTag.c
    ${lame_src}/version.c
    $<$<BOOL:${lame_xmm}>:${lame_src}/vector/xmm_quantize_sub.c>)

target_include_directories(label_lame PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}"
    "${lame_SOURCE_DIR}/include"
    "${lame_src}")
target_compile_definitions(label_lame PRIVATE HAVE_CONFIG_H)

# The file name Tracktion looks for (LibLameEncoderAudioFormat::getDefaultLibraryName).
set_target_properties(label_lame PROPERTIES
    OUTPUT_NAME mp3lame
    WINDOWS_EXPORT_ALL_SYMBOLS ON   # LAME's own lame.def lists a function 3.100 doesn't have
    C_VISIBILITY_PRESET default
    POSITION_INDEPENDENT_CODE ON)

if(WIN32)
    set_target_properties(label_lame PROPERTIES PREFIX "lib")   # libmp3lame.dll
elseif(NOT APPLE)
    set_target_properties(label_lame PROPERTIES SOVERSION 0)    # libmp3lame.so.0
endif()

# Encoding is heavy maths: optimised even in Debug builds (as WORLD is), and LAME's own warnings
# aren't ours to fix.
if(MSVC)
    string(REPLACE "/RTC1" "" CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG}")
    target_compile_options(label_lame PRIVATE $<$<CONFIG:Debug>:/O2 /Ob2> /W0)
else()
    target_compile_options(label_lame PRIVATE $<$<CONFIG:Debug>:-O2> -w)
endif()

# Puts the library (and LAME's licence) next to a target's executable, where Tracktion looks first.
function(label_ship_lame target)
    add_dependencies(${target} label_lame)
    get_target_property(bundle ${target} MACOSX_BUNDLE)
    if(APPLE AND bundle)
        set(where "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Frameworks")
    elseif(APPLE)
        # A plain executable (LabelTests): on macOS Tracktion looks only in ../Frameworks and
        # ../Resources from the executable (LAMEManager), never beside it.
        set(where "$<TARGET_FILE_DIR:${target}>/../Frameworks")
    else()
        set(where "$<TARGET_FILE_DIR:${target}>")
    endif()
    if(APPLE OR WIN32)
        set(lame_file "$<TARGET_FILE:label_lame>")
    else()
        set(lame_file "$<TARGET_SONAME_FILE:label_lame>")
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${where}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${lame_file}" "${where}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${LABEL_LAME_LICENCE}" "${where}/LAME-COPYING.txt"
        VERBATIM)
endfunction()
