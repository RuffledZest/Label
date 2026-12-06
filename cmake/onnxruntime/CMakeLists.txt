# ONNX Runtime 1.32.0 (MIT): runs DiffSinger's models, in the voice helper (LabelVoiceHost) only;
# Label itself never loads it.
#
# For now this is Microsoft's official build, from NuGet (owner's decision, 6 Dec 2026): the source
# repository (github.com/microsoft/onnxruntime) has been missing from GitHub since mid-November 2026,
# so Label can't build it without telemetry yet (docs/plan-m6.md, step 1). Its telemetry is switched
# off in the helper (engine/voicehost/Onnx.cpp). When the source is back, this module is replaced by
# our own --no_telemetry build of the same version; the helper's code doesn't change.
#
# The package is fetched at configure time and checked against its SHA-256 (NuGet's own published
# SHA-512 matched it on 6 Dec 2026). Only the headers, this platform's library and the notices are
# unpacked from it.
set(LABEL_ORT_VERSION 1.32.0)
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
