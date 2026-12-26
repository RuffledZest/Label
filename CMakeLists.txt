cmake_minimum_required(VERSION 3.25)

# The product name and identifiers live only in product.json, so renaming the
# app later is a one-file edit. CMake reads it here; the UI imports it in Vite.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/product.json" LABEL_PRODUCT_JSON)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS product.json)
foreach(key name id version company bundleId projectExtension repository community)
    string(JSON LABEL_PRODUCT_${key} GET "${LABEL_PRODUCT_JSON}" ${key})
endforeach()

project(${LABEL_PRODUCT_id} VERSION ${LABEL_PRODUCT_version} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The same sums on every platform: Clang and GCC may fuse a * b + c into one FMA instruction (one
# rounding instead of two), MSVC doesn't. On Apple Silicon that changed the last bit of a frame's
# time in the UTAU renderer, a frame came out voiced on one side and unvoiced on the other, and the
# rest of the phrase was sung a few samples apart (English golden audio, macOS, Dec 2026).
if(NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()

# ON: the window loads the Vite dev server (hot reload while editing the UI).
# OFF: the built UI is zipped and embedded in the executable.
option(LABEL_UI_DEV_SERVER "Load the UI from the Vite dev server instead of embedding it" OFF)
set(LABEL_UI_DEV_SERVER_URL "http://localhost:5173" CACHE STRING "Vite dev server URL")

# Small local fixes to submodules live in patches/<name> (patches/juce, patches/tracktion_engine)
# and are applied here, once per clone. Each patch says why it exists; drop it when upstream
# ships the fix.
find_package(Git REQUIRED)
foreach(dep IN ITEMS JUCE tracktion_engine)
    string(TOLOWER "${dep}" dep_dir)
    file(GLOB label_dep_patches "${CMAKE_CURRENT_SOURCE_DIR}/patches/${dep_dir}/*.patch")
    foreach(patch IN LISTS label_dep_patches)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" apply --reverse --check --ignore-whitespace "${patch}"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/${dep}"
            RESULT_VARIABLE already_applied OUTPUT_QUIET ERROR_QUIET)
        if(NOT already_applied EQUAL 0)
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace --whitespace=nowarn "${patch}"
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/${dep}"
                RESULT_VARIABLE apply_failed)
            if(apply_failed)
                # Say why, so a failure on another machine or CI can be fixed from the log alone.
                execute_process(
                    COMMAND "${GIT_EXECUTABLE}" --version
                    COMMAND_ECHO STDOUT
                    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/${dep}")
                execute_process(
                    COMMAND "${GIT_EXECUTABLE}" log -1 --format=%H
                    COMMAND_ECHO STDOUT
                    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/${dep}")
                execute_process(
                    COMMAND "${GIT_EXECUTABLE}" status --porcelain
                    COMMAND_ECHO STDOUT
                    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/${dep}")
                execute_process(
                    COMMAND "${GIT_EXECUTABLE}" apply --check --verbose --ignore-whitespace "${patch}"
                    COMMAND_ECHO STDOUT
                    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/${dep}")
                message(FATAL_ERROR "Could not apply ${patch} to external/${dep}. If ${dep} was updated, refresh the patch.")
            endif()
            message(STATUS "Applied ${dep} patch: ${patch}")
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${patch}")
    endforeach()
endforeach()

add_subdirectory(external/JUCE)
add_subdirectory(external/tracktion_engine/modules)
add_subdirectory(cmake/world)
add_subdirectory(cmake/cmudict)
add_subdirectory(cmake/lame)
add_subdirectory(cmake/clap)
add_subdirectory(cmake/rapidyaml)
add_subdirectory(cmake/onnxruntime)

# "Label Vocal", the vocal engine as a VST3/CLAP plugin for other DAWs (M7, engine/plugin). Off
# until it sings: turning it on fetches clap-juce-extensions (cmake/clap-juce-extensions).
option(LABEL_BUILD_PLUGIN "Build the Label Vocal plugin (VST3, CLAP)" OFF)
if(LABEL_BUILD_PLUGIN)
    add_subdirectory(cmake/clap-juce-extensions)
endif()

add_subdirectory(ui)
add_subdirectory(engine)

option(LABEL_BUILD_TESTS "Build the C++ unit tests" ON)
if(LABEL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
