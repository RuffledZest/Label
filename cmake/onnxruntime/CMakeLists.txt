# ONNX Runtime 1.32.0 (MIT): runs DiffSinger's models, in the voice helper (LabelVoiceHost) only;
# Label itself never loads it.
#
# Two ways to get it:
# - Label's own build from source, with telemetry compiled out (Vocal Pro step 8): build it with
#   tools/onnx/build-onnxruntime-windows.ps1 and configure with -DLABEL_ORT_BUILD=<its folder>.
# - Otherwise Microsoft's official build, from NuGet (the default, and the fallback): its telemetry
#   is switched off in the helper (engine/voicehost/Onnx.cpp).
# The helper's code is the same for both.
#
# The package is fetched at configure time and checked against its SHA-256 (NuGet's own published
# SHA-512 matched it on 6 Dec 2026). Only the headers, this platform's library and the notices are
# unpacked from it.
set(LABEL_ORT_VERSION 1.32.0)

set(LABEL_ORT_BUILD "" CACHE PATH "Label's own ONNX Runtime build (a folder from tools/onnx/build-onnxruntime-*); empty: Microsoft's NuGet package")

if(LABEL_ORT_BUILD)
    if(WIN32)
        set(library "${LABEL_ORT_BUILD}/lib/onnxruntime.dll")
        set(LABEL_ORT_RUNTIME_NAME "onnxruntime.dll")
    elseif(APPLE)
        set(library "${LABEL_ORT_BUILD}/lib/libonnxruntime.dylib")
        set(LABEL_ORT_RUNTIME_NAME "libonnxruntime.1.dylib")
    else()
        set(library "${LABEL_ORT_BUILD}/lib/libonnxruntime.so")
        set(LABEL_ORT_RUNTIME_NAME "libonnxruntime.so.1")
    endif()

    foreach(needed "${library}" "${LABEL_ORT_BUILD}/include/onnxruntime_cxx_api.h" "${LABEL_ORT_BUILD}/LICENSE"
                   "${LABEL_ORT_BUILD}/ThirdPartyNotices.txt" "${LABEL_ORT_BUILD}/BUILD-INFO.txt")
        if(NOT EXISTS "${needed}")
            message(FATAL_ERROR "LABEL_ORT_BUILD (${LABEL_ORT_BUILD}) has no ${needed}. Build it with tools/onnx/build-onnxruntime-windows.ps1, or leave LABEL_ORT_BUILD empty for Microsoft's package.")
        endif()
    endforeach()

    file(STRINGS "${LABEL_ORT_BUILD}/BUILD-INFO.txt" _label_ort_info LIMIT_COUNT 2)
    list(JOIN _label_ort_info " / " _label_ort_info)
    message(STATUS "ONNX Runtime: Label's own build (${LABEL_ORT_BUILD}): ${_label_ort_info}")

    add_library(label_onnxruntime SHARED IMPORTED GLOBAL)
    set_target_properties(label_onnxruntime PROPERTIES
        IMPORTED_LOCATION "${library}"
        INTERFACE_INCLUDE_DIRECTORIES "${LABEL_ORT_BUILD}/include")
    if(WIN32)
        set_target_properties(label_onnxruntime PROPERTIES IMPORTED_IMPLIB "${LABEL_ORT_BUILD}/lib/onnxruntime.lib")
    endif()

    set(LABEL_ORT_RUNTIME "${library}" CACHE INTERNAL "")
    set(LABEL_ORT_RUNTIME_NAME "${LABEL_ORT_RUNTIME_NAME}" CACHE INTERNAL "")
    set(LABEL_ORT_NOTICES "${LABEL_ORT_BUILD}/LICENSE;${LABEL_ORT_BUILD}/ThirdPartyNotices.txt" CACHE INTERNAL "")
    return()
endif()

set(LABEL_ORT_SHA256 a9150bc2992cbbb6722070da9910e1ffa989a8bfc67bdd5bb8e745ca755641db)
set(LABEL_ORT_DIR "${CMAKE_BINARY_DIR}/_deps/onnxruntime-${LABEL_ORT_VERSION}")
set(package "${LABEL_ORT_DIR}/Microsoft.ML.OnnxRuntime.${LABEL_ORT_VERSION}.nupkg")
set(unpacked "${LABEL_ORT_DIR}/unpacked")

if(EXISTS "${package}")
    file(SHA256 "${package}" _label_ort_hash)
endif()

if(NOT _label_ort_hash STREQUAL LABEL_ORT_SHA256)
    message(STATUS "Downloading ONNX Runtime ${LABEL_ORT_VERSION} (Microsoft's NuGet package, ~180 MB, once)")
    file(DOWNLOAD
        "https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/${LABEL_ORT_VERSION}/microsoft.ml.onnxruntime.${LABEL_ORT_VERSION}.nupkg"
        "${package}"
        EXPECTED_HASH SHA256=${LABEL_ORT_SHA256}
        TLS_VERIFY ON)
    file(REMOVE_RECURSE "${unpacked}")
endif()

# This platform's library, the name it is linked as, and the name it must have at run time.
if(WIN32)
    set(library "runtimes/win-x64/native/onnxruntime.dll")
    set(LABEL_ORT_RUNTIME_NAME "onnxruntime.dll")
elseif(APPLE)
    set(library "runtimes/osx-arm64/native/libonnxruntime.dylib")
    set(LABEL_ORT_RUNTIME_NAME "libonnxruntime.1.dylib")     # its install name: @rpath/libonnxruntime.1.dylib
else()
    set(library "runtimes/linux-x64/native/libonnxruntime.so")
    set(LABEL_ORT_RUNTIME_NAME "libonnxruntime.so.1")        # its SONAME
endif()

if(NOT EXISTS "${unpacked}/${library}")
    file(ARCHIVE_EXTRACT INPUT "${package}" DESTINATION "${unpacked}"
         PATTERNS "build/native/include/*" "${library}" "runtimes/win-x64/native/onnxruntime.lib"
                  "LICENSE" "ThirdPartyNotices.txt" "Privacy.md")
endif()

add_library(label_onnxruntime SHARED IMPORTED GLOBAL)
set_target_properties(label_onnxruntime PROPERTIES
    IMPORTED_LOCATION "${unpacked}/${library}"
    INTERFACE_INCLUDE_DIRECTORIES "${unpacked}/build/native/include")

if(WIN32)
    set_target_properties(label_onnxruntime PROPERTIES IMPORTED_IMPLIB "${unpacked}/runtimes/win-x64/native/onnxruntime.lib")
endif()

# What label_ship_voice_host copies next to the helper: the library under its run-time name, and
# its licence and third-party notices (MIT asks for them to travel with it).
set(LABEL_ORT_RUNTIME "${unpacked}/${library}" CACHE INTERNAL "")
set(LABEL_ORT_RUNTIME_NAME "${LABEL_ORT_RUNTIME_NAME}" CACHE INTERNAL "")
set(LABEL_ORT_NOTICES "${unpacked}/LICENSE;${unpacked}/ThirdPartyNotices.txt" CACHE INTERNAL "")
