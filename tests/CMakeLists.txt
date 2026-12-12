# C++ unit tests (doctest, which Tracktion Engine already bundles).
# Built as their own console app with a different product name, so tests use
# their own data folders and never touch a real user's songs or settings.

add_subdirectory(fixtures)
add_subdirectory(fixtures/misbehaving ${CMAKE_CURRENT_BINARY_DIR}/misbehaving-plugins)

juce_add_console_app(LabelTests PRODUCT_NAME "LabelTests")

target_sources(LabelTests PRIVATE
    unit/main.cpp
    unit/AudioDevicesTests.cpp
    unit/AutomationTests.cpp
    unit/ProjectFormatTests.cpp
    unit/ProjectTests.cpp
    unit/RecordingTests.cpp
    unit/TakesTests.cpp
    unit/RecoveryAndPeaksTests.cpp
    unit/RenderTests.cpp
    unit/InstrumentTests.cpp
    unit/LabelVocalPluginTests.cpp
    unit/ExportTests.cpp
    unit/EffectsTests.cpp
    unit/PluginHostTests.cpp
    unit/SendsTests.cpp
    unit/SongEndTests.cpp
    unit/ClipEditsTests.cpp
    unit/TestVoice.cpp
    unit/DiffSingerInputsTests.cpp
    unit/DiffSingerVoiceTests.cpp
    unit/VoiceHostTests.cpp
    unit/AiToolsTests.cpp
    unit/AiChatTests.cpp
    unit/AiProviderTests.cpp
    unit/AiMusicTests.cpp
    unit/ArpasingTests.cpp
    unit/TempoTests.cpp
    unit/MarkersTests.cpp
    unit/SectionsTests.cpp
    unit/EnglishTests.cpp
    unit/VocalTests.cpp
    unit/VocalTrackTests.cpp
    unit/SoundEditTests.cpp
    unit/ClipVoiceTests.cpp
    unit/TempoMapTests.cpp
    unit/VocalScoreTests.cpp
    unit/LinksTests.cpp
    unit/UndoHistoryTests.cpp
    unit/VoiceTermsTests.cpp
    unit/ScoreImportTests.cpp
    unit/MidiInputTests.cpp
    unit/MidiCaptureTests.cpp
    unit/LiveToneTests.cpp
    unit/LatencyProbeTests.cpp
    unit/MidiExportTests.cpp
    unit/VoiceDiagnosis.cpp
    # Engine code under test
    ${CMAKE_SOURCE_DIR}/engine/ai/Agent.cpp
    ${CMAKE_SOURCE_DIR}/engine/ai/Chat.cpp
    ${CMAKE_SOURCE_DIR}/engine/ai/Keys.cpp
    ${CMAKE_SOURCE_DIR}/engine/ai/Harness.cpp
    ${CMAKE_SOURCE_DIR}/engine/ai/Music.cpp
    ${CMAKE_SOURCE_DIR}/engine/ai/Provider.cpp
    ${CMAKE_SOURCE_DIR}/engine/ai/Tools.cpp
    ${CMAKE_SOURCE_DIR}/engine/clap/ClapFormat.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Automation.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Effects.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Exporter.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Instruments.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Sends.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/ClipEdits.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Markers.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Sections.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/SongEnd.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Tempo.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/PeakCache.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/PluginLibrary.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Project.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/ProjectFormat.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Recording.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/MidiInput.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/MidiCapture.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/LatencyProbe.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/MidiExport.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Takes.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Recovery.cpp
    ${CMAKE_SOURCE_DIR}/engine/dsp/Limiter.cpp
    ${CMAKE_SOURCE_DIR}/engine/daw/Vocals.cpp
    ${CMAKE_SOURCE_DIR}/engine/isolation/IsolatedPlugin.cpp
    ${CMAKE_SOURCE_DIR}/engine/isolation/SharedMemory.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/core/VocalNotes.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/core/VocalScore.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/core/VoiceTerms.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/core/ScoreImport.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/diffsinger/Inputs.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/diffsinger/Voice.cpp
    ${CMAKE_SOURCE_DIR}/engine/voicehost/VoiceHost.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/english/English.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/english/Pronounce.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/english/Arpasing.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/core/VocalPlugin.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/core/LiveTone.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/core/VocalRenderer.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/core/PhraseSinger.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/utau/Kana.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/utau/Phonemizer.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/utau/Synthesizer.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/utau/TextEncoding.cpp
    ${CMAKE_SOURCE_DIR}/engine/vocal/utau/Voicebank.cpp)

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
    # MP3: export through LAME (cmake/lame, loaded at runtime) and JUCE's own MP3 reader
    # (loudness of exported MP3s, importing MP3s). MP3's patents expired in 2017.
    JUCE_USE_LAME_AUDIO_FORMAT=1
    TRACKTION_ENABLE_LIBLAME=1
    JUCE_USE_MP3AUDIOFORMAT=1
    LABEL_TEST_PLUGIN_DIR="${CMAKE_CURRENT_BINARY_DIR}/fixtures"
    LABEL_MISBEHAVING_PLUGIN_DIR="${CMAKE_CURRENT_BINARY_DIR}/misbehaving-plugins"
    LABEL_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
    # Let JUCE's crash handler print a stack trace instead of doctest swallowing the crash.
    DOCTEST_CONFIG_NO_WINDOWS_SEH
    DOCTEST_CONFIG_NO_POSIX_SIGNALS)

target_link_libraries(LabelTests
    PRIVATE
        label_world
        label_clap
        label_yaml
        LabelEnglishData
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

if(APPLE)
    target_compile_definitions(LabelTests PRIVATE JUCE_PLUGINHOST_AU=1) # as LabelApp
    target_link_libraries(LabelTests PRIVATE iconv "-framework Security" "-framework CoreAudioKit")
endif()

add_dependencies(LabelTests LabelTestGain_VST3 LabelTestSynth_VST3 LabelTestOctave_VST3 LabelTestClap LabelTestCrash_VST3 LabelTestHang_VST3)
add_test(NAME unit COMMAND LabelTests)

if(MSVC)
    target_compile_options(LabelTests PRIVATE /utf-8) # sources are UTF-8 (kana in literals)
endif()

label_ship_lame(LabelTests)
label_ship_plugin_host(LabelTests)
label_ship_voice_host(LabelTests)

# The tiny ONNX model the voice helper's tests run (tools/onnx/make-test-model.py writes it), copied
# next to the test program rather than passed as a compile definition: a new definition would
# recompile every file of LabelTests, JUCE and Tracktion included.
add_custom_target(LabelTests_OnnxFixture ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:LabelTests>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/onnx/add-mul.onnx" "$<TARGET_FILE_DIR:LabelTests>/add-mul.onnx"
    VERBATIM)
add_dependencies(LabelTests LabelTests_OnnxFixture)

# "Label Vocal", the plugin (M7), copied next to the test program into LabelVocal/ so its tests can
# load it as a DAW would (tests/unit/LabelVocalPluginTests.cpp). Without LABEL_BUILD_PLUGIN those
# tests skip. A copy rather than a compile definition, for the same reason as the ONNX fixture.
if(LABEL_BUILD_PLUGIN)
    get_target_property(label_vocal_vst3 LabelVocal_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
    set(label_vocal_dest "$<TARGET_FILE_DIR:LabelTests>/LabelVocal")
    add_custom_target(LabelTests_VocalPlugin ALL
        COMMAND ${CMAKE_COMMAND} -E remove_directory "${label_vocal_dest}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${label_vocal_dest}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${label_vocal_vst3}" "${label_vocal_dest}/Label Vocal.vst3"
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:LabelVocal_CLAP>" "${label_vocal_dest}/Label Vocal.clap"
        VERBATIM)
    add_dependencies(LabelTests_VocalPlugin LabelVocal_VST3 LabelVocal_CLAP)
    add_dependencies(LabelTests LabelTests_VocalPlugin)
endif()
