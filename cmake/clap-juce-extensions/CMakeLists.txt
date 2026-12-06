# clap-juce-extensions (MIT, free-audio): builds a JUCE plugin as a CLAP plugin too, which JUCE 8
# can't do by itself. Used for "Label Vocal" (engine/plugin), M7. Pinned to a commit of its main
# branch (4 Dec 2026, tested by its CI with JUCE 7, 8 and 9; its last release tag is from 2022).
#
# It expects two git submodules (clap and clap-helpers, both MIT) in clap-libs/; a source tarball
# doesn't carry submodules, so each is fetched at the commit the wrapper pins and placed there.
# Every tarball is checked against its SHA-256. Its examples stay off (they would download a
# second JUCE).
include(FetchContent)

set(CLAP_JUCE_EXTENSIONS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

FetchContent_Declare(label_cje
    URL "https://github.com/free-audio/clap-juce-extensions/archive/1a1f724153f7fe9960804b045d8d708f3eb29ac3.tar.gz"
    URL_HASH SHA256=6a3c515103f4f09355fbccd26d72c16b5c6149897c5348c5fd867a99d419a7aa
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR "label-download-only") # no such folder: download only, added below
FetchContent_MakeAvailable(label_cje)

# clap 1.2.10 (the same release cmake/clap uses for hosting), at the wrapper's pinned commit.
FetchContent_Declare(label_cje_clap
    URL "https://github.com/free-audio/clap/archive/195b42a004144fab0b3cf95e9c067187d15365b7.tar.gz"
    URL_HASH SHA256=30f68830ee462dbe86acf0cdb57743cfb9539c6f1fa0d3e2275aa1b06b179cca
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${label_cje_SOURCE_DIR}/clap-libs/clap"
    SOURCE_SUBDIR "label-download-only")
FetchContent_Declare(label_cje_clap_helpers
    URL "https://github.com/free-audio/clap-helpers/archive/a380c978f429103e08afc1d17e9efbf3e3c96ee2.tar.gz"
    URL_HASH SHA256=e902dd65e6b3996c656ece9dfb09e57d7cc28b118ba482cbdf61a1dbdf27abbf
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${label_cje_SOURCE_DIR}/clap-libs/clap-helpers"
    SOURCE_SUBDIR "label-download-only")
FetchContent_MakeAvailable(label_cje_clap label_cje_clap_helpers)

# Defines clap_juce_extensions_plugin(), used by engine/plugin.
add_subdirectory("${label_cje_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/cje" EXCLUDE_FROM_ALL)
