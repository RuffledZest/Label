# VocalStress: sings one song with a UTAU voicebank on many threads at once, over and over, sharing
# one analysis cache, as Label's render threads do. A small program of its own (only JUCE's core
# and audio modules, WORLD and the vocal engine), so it can be built with AddressSanitizer without
# building all of Label. See README.md here.
#
#   cmake -S tools/vocal-stress -B build/vocal-stress -G "Visual Studio 17 2022" -DVOCAL_STRESS_ASAN=ON
#   cmake --build build/vocal-stress --config RelWithDebInfo -- -m:1 -p:CL_MPCount=3

cmake_minimum_required(VERSION 3.25)
project(VocalStress VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(VOCAL_STRESS_ASAN "Build with AddressSanitizer (finds bad memory writes where they happen)" ON)

get_filename_component(label_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

if(VOCAL_STRESS_ASAN)
    if(MSVC)
        # AddressSanitizer can't be combined with the debug run-time checks (/RTC) or incremental links.
        string(REGEX REPLACE "/RTC[1csu]+" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
        string(REGEX REPLACE "/RTC[1csu]+" "" CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG}")
        add_compile_options(/fsanitize=address /Zi)
        add_link_options(/INCREMENTAL:NO /DEBUG)
    else()
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=address)
    endif()
endif()

# The same JUCE (with Label's patches, applied when Label is configured) and WORLD as Label.
add_subdirectory("${label_root}/external/JUCE" JUCE)

# WORLD, as cmake/world builds it (that file finds WORLD from CMAKE_SOURCE_DIR, which is this
# folder here). Instrumented too: an overrun inside WORLD is as interesting as one in Label.
set(world_src "${label_root}/external/World/src")
add_library(label_world STATIC
    ${world_src}/cheaptrick.cpp ${world_src}/codec.cpp ${world_src}/common.cpp ${world_src}/d4c.cpp
    ${world_src}/dio.cpp ${world_src}/fft.cpp ${world_src}/harvest.cpp ${world_src}/matlabfunctions.cpp
    ${world_src}/stonemask.cpp ${world_src}/synthesis.cpp)
target_include_directories(label_world PUBLIC "${world_src}")
if(MSVC)
    target_compile_options(label_world PRIVATE /W0)
endif()

# The English dictionary, as cmake/cmudict embeds it.
set(label_cmudict_zip "${CMAKE_CURRENT_BINARY_DIR}/cmudict.zip")
add_custom_command(
    OUTPUT "${label_cmudict_zip}"
    COMMAND "${CMAKE_COMMAND}" -E chdir "${label_root}/external/cmudict"
            "${CMAKE_COMMAND}" -E tar cf "${label_cmudict_zip}" --format=zip cmudict.dict
    DEPENDS "${label_root}/external/cmudict/cmudict.dict"
    VERBATIM)
juce_add_binary_data(LabelEnglishData NAMESPACE LabelEnglish HEADER_NAME LabelEnglishData.h SOURCES "${label_cmudict_zip}")

# rapidyaml, as cmake/rapidyaml fetches it (DiffSinger voice files; linked because the render
# cache, VocalRenderer, knows both kinds of voice).
set(LABEL_RYML_VERSION 0.16.0)
set(LABEL_RYML_SHA256 0d0b8076174cf62f034406b03529fda542ebc9a17506d3bd6d949aedc4bfa6ab)
set(LABEL_RYML_DIR "${CMAKE_BINARY_DIR}/_deps/rapidyaml-${LABEL_RYML_VERSION}")
if(NOT EXISTS "${LABEL_RYML_DIR}/ryml_all.hpp")
    file(DOWNLOAD
        "https://github.com/biojppm/rapidyaml/releases/download/v${LABEL_RYML_VERSION}/rapidyaml.v${LABEL_RYML_VERSION}.singlehdr.hpp"
        "${LABEL_RYML_DIR}/ryml_all.hpp" EXPECTED_HASH SHA256=${LABEL_RYML_SHA256} TLS_VERIFY ON)
endif()
add_library(label_yaml STATIC "${label_root}/cmake/rapidyaml/ryml.cpp" "${label_root}/engine/vocal/diffsinger/Yaml.cpp")
target_include_directories(label_yaml SYSTEM PRIVATE "${LABEL_RYML_DIR}")
target_include_directories(label_yaml PRIVATE "${label_root}/engine")
target_compile_definitions(label_yaml PRIVATE RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS)
if(MSVC)
    target_compile_options(label_yaml PRIVATE /EHsc /utf-8 /w)
endif()

juce_add_console_app(VocalStress PRODUCT_NAME "VocalStress")

target_sources(VocalStress PRIVATE
    VocalStress.cpp
    "${label_root}/engine/vocal/core/PhraseSinger.cpp"
    "${label_root}/engine/vocal/core/RenderQueue.cpp"
    "${label_root}/engine/vocal/core/VocalNotes.cpp"
    "${label_root}/engine/vocal/core/VocalRenderer.cpp"
    "${label_root}/engine/vocal/diffsinger/Inputs.cpp"
    "${label_root}/engine/vocal/diffsinger/Voice.cpp"
    "${label_root}/engine/voicehost/VoiceHost.cpp"
    "${label_root}/engine/vocal/core/VocalScore.cpp"
    "${label_root}/engine/vocal/english/English.cpp"
    "${label_root}/engine/vocal/english/Pronounce.cpp"
    "${label_root}/engine/vocal/english/Arpasing.cpp"
    "${label_root}/engine/vocal/utau/Kana.cpp"
    "${label_root}/engine/vocal/utau/Phonemizer.cpp"
    "${label_root}/engine/vocal/utau/Synthesizer.cpp"
    "${label_root}/engine/vocal/utau/TextEncoding.cpp"
    "${label_root}/engine/vocal/utau/Voicebank.cpp")

target_include_directories(VocalStress PRIVATE "${label_root}/engine")
target_compile_definitions(VocalStress PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)

target_link_libraries(VocalStress
    PRIVATE
        label_world
        label_yaml
        LabelEnglishData
        juce::juce_events
        juce::juce_data_structures
        juce::juce_audio_formats
        juce::juce_audio_basics
        juce::juce_core
    PUBLIC
        juce::juce_recommended_config_flags)

if(MSVC)
    target_compile_options(VocalStress PRIVATE /utf-8)
endif()

if(APPLE)
    target_link_libraries(VocalStress PRIVATE iconv)
endif()
