# C++ unit tests (doctest, which Tracktion Engine already bundles).
# Built as their own console app with a different product name, so tests use
# their own data folders and never touch a real user's songs or settings.

add_subdirectory(fixtures)

juce_add_console_app(LabelTests PRODUCT_NAME "LabelTests")

target_sources(LabelTests PRIVATE
    unit/main.cpp
    unit/ProjectFormatTests.cpp
    unit/ProjectTests.cpp
    unit/RecoveryAndPeaksTests.cpp
    unit/RenderTests.cpp
    unit/InstrumentTests.cpp
    unit/ExportTests.cpp
    unit/EffectsTests.cpp
    unit/PluginHostTests.cpp
    unit/SendsTests.cpp
    # Engine code under test
    ${CMAKE_SOURCE_DIR}/engine/daw/Effects.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Exporter.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Instruments.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Sends.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/PeakCache.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/PluginLibrary.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Project.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/ProjectFormat.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Recovery.cpp
    ${CMAKE_SOURCE_DIR}/engine/dsp/Limiter.cpp)

target_include_directories(LabelTests PRIVATE
    "${CMAKE_SOURCE_DIR}/engine"
    "${CMAKE_SOURCE_DIR}/external/tracktion_engine/modules/3rd_party/doctest")

target_compile_definitions(LabelTests PRIVATE
    LABEL_PRODUCT_NAME="LabelTests"
    LABEL_PRODUCT_ID="labeltests"
    LABEL_PRODUCT_VERSION="${LABEL_PRODUCT_version}"
    LABEL_PROJECT_EXTENSION="${LABEL_PRODUCT_projectExtension}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_PLUGINHOST_VST3=1
    LABEL_TEST_PLUGIN_DIR="${CMAKE_CURRENT_BINARY_DIR}/fixtures"
    # Let JUCE's crash handler print a stack trace instead of doctest swallowing the crash.
    DOCTEST_CONFIG_NO_WINDOWS_SEH
    DOCTEST_CONFIG_NO_POSIX_SIGNALS)

target_link_libraries(LabelTests
    PRIVATE
        tracktion::tracktion_core
        tracktion::tracktion_engine
        tracktion::tracktion_graph
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(LabelTests PRIVATE atomic) # Tracktion Engine needs libatomic on Linux
endif()

add_dependencies(LabelTests LabelTestGain_VST3 LabelTestSynth_VST3)
add_test(NAME unit COMMAND LabelTests)
