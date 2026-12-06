# rapidyaml 0.16.0 (MIT; bundles c4core MIT, fast_float MIT, debugbreak BSD-2): reads the YAML
# files of DiffSinger voices (engine/vocal/diffsinger). Its single-header release is fetched at
# configure time and checked against its SHA-256; ryml.cpp compiles it once.
set(LABEL_RYML_VERSION 0.16.0)
set(LABEL_RYML_SHA256 0d0b8076174cf62f034406b03529fda542ebc9a17506d3bd6d949aedc4bfa6ab)
set(LABEL_RYML_DIR "${CMAKE_BINARY_DIR}/_deps/rapidyaml-${LABEL_RYML_VERSION}")
set(LABEL_RYML_HEADER "${LABEL_RYML_DIR}/ryml_all.hpp")

if(EXISTS "${LABEL_RYML_HEADER}")
    file(SHA256 "${LABEL_RYML_HEADER}" _label_ryml_hash)
endif()

if(NOT _label_ryml_hash STREQUAL LABEL_RYML_SHA256)
    file(DOWNLOAD
        "https://github.com/biojppm/rapidyaml/releases/download/v${LABEL_RYML_VERSION}/rapidyaml.v${LABEL_RYML_VERSION}.singlehdr.hpp"
        "${LABEL_RYML_HEADER}"
        EXPECTED_HASH SHA256=${LABEL_RYML_SHA256}
        TLS_VERIFY ON)
endif()

# label_yaml = rapidyaml + Label's small wrapper over it (engine/vocal/diffsinger/Yaml). Nothing of
# rapidyaml (include folder, defines) is passed on to the targets that link it: they only see
# Yaml.h, so adding it to a target doesn't change how that target's other files are compiled
# (which would rebuild all of JUCE and Tracktion inside it).
add_library(label_yaml STATIC ryml.cpp "${CMAKE_SOURCE_DIR}/engine/vocal/diffsinger/Yaml.cpp")
target_include_directories(label_yaml SYSTEM PRIVATE "${LABEL_RYML_DIR}")
target_include_directories(label_yaml PRIVATE "${CMAKE_SOURCE_DIR}/engine")
# Parse errors throw (the wrapper catches them) instead of ending the program.
target_compile_definitions(label_yaml PRIVATE RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS)
target_compile_features(label_yaml PRIVATE cxx_std_17)

if(MSVC)
    target_compile_options(label_yaml PRIVATE /EHsc /utf-8)
    set_source_files_properties(ryml.cpp PROPERTIES COMPILE_OPTIONS "/w")
else()
    set_source_files_properties(ryml.cpp PROPERTIES COMPILE_OPTIONS "-w")
    set_target_properties(label_yaml PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()
