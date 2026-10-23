# CLAP 1.2.10 (MIT): the plugin standard's C headers, nothing to build. Label hosts CLAP plugins
# itself (engine/clap), since neither JUCE nor Tracktion does. The release tarball is fetched at
# configure time and checked against its SHA-256.
include(FetchContent)

FetchContent_Declare(clap
    URL "https://github.com/free-audio/clap/archive/refs/tags/1.2.10.tar.gz"
    URL_HASH SHA256=58fdb977c6678859c15d57942378b651399178f49a3a8ecad1813b9f231dc096
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    # Only the headers: a folder without a CMakeLists.txt keeps CLAP's own (tests, install
    # rules) out of the build.
    SOURCE_SUBDIR include)
FetchContent_MakeAvailable(clap)

add_library(label_clap INTERFACE)
target_include_directories(label_clap SYSTEM INTERFACE "${clap_SOURCE_DIR}/include")
