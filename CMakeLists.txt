cmake_minimum_required(VERSION 3.25)

# The product name and identifiers live only in product.json, so renaming the
# app later is a one-file edit. CMake reads it here; the UI imports it in Vite.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/product.json" LABEL_PRODUCT_JSON)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS product.json)
foreach(key name id version company bundleId projectExtension)
    string(JSON LABEL_PRODUCT_${key} GET "${LABEL_PRODUCT_JSON}" ${key})
endforeach()

project(${LABEL_PRODUCT_id} VERSION ${LABEL_PRODUCT_version} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ON: the window loads the Vite dev server (hot reload while editing the UI).
# OFF: the built UI is zipped and embedded in the executable.
option(LABEL_UI_DEV_SERVER "Load the UI from the Vite dev server instead of embedding it" OFF)
set(LABEL_UI_DEV_SERVER_URL "http://localhost:5173" CACHE STRING "Vite dev server URL")

# Small local fixes to JUCE live in patches/juce and are applied to the submodule here,
# once per clone. Each patch says why it exists; drop it when JUCE ships the fix.
find_package(Git REQUIRED)
file(GLOB label_juce_patches "${CMAKE_CURRENT_SOURCE_DIR}/patches/juce/*.patch")
foreach(patch IN LISTS label_juce_patches)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" apply --reverse --check --ignore-whitespace "${patch}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE"
        RESULT_VARIABLE already_applied OUTPUT_QUIET ERROR_QUIET)
    if(NOT already_applied EQUAL 0)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace --whitespace=nowarn "${patch}"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE"
            RESULT_VARIABLE apply_failed)
        if(apply_failed)
            # Say why, so a failure on another machine or CI can be fixed from the log alone.
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" --version
                COMMAND_ECHO STDOUT
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE")
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" log -1 --format=%H
                COMMAND_ECHO STDOUT
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE")
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" status --porcelain
                COMMAND_ECHO STDOUT
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE")
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" apply --check --verbose --ignore-whitespace "${patch}"
                COMMAND_ECHO STDOUT
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE")
            message(FATAL_ERROR "Could not apply ${patch} to external/JUCE. If JUCE was updated, refresh the patch.")
        endif()
        message(STATUS "Applied JUCE patch: ${patch}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${patch}")
endforeach()

add_subdirectory(external/JUCE)
add_subdirectory(external/tracktion_engine/modules)
add_subdirectory(cmake/world)
add_subdirectory(cmake/cmudict)
add_subdirectory(cmake/lame)
add_subdirectory(cmake/clap)
add_subdirectory(ui)
add_subdirectory(engine)

option(LABEL_BUILD_TESTS "Build the C++ unit tests" ON)
if(LABEL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
