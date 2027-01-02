# C++ unit tests (doctest, which Tracktion Engine already bundles).
# Built as their own console app with a different product name, so tests use
# their own data folders and never touch a real user's songs or settings.

add_subdirectory(fixtures)
add_subdirectory(fixtures/misbehaving ${CMAKE_CURRENT_BINARY_DIR}/misbehaving-plugins)

juce_add_console_app(LabelTests PRODUCT_NAME "LabelTests")

# The engine code under test: the same list the app compiles (engine/EngineSources.cmake).
include(${CMAKE_SOURCE_DIR}/engine/EngineSources.cmake)
list(TRANSFORM LABEL_ENGINE_SOURCES PREPEND "${CMAKE_SOURCE_DIR}/engine/" OUTPUT_VARIABLE label_engine_sources)

target_sources(LabelTests PRIVATE
    ${label_engine_sources}
    unit/LoudnessTests.cpp
    unit/CausesTests.cpp
    unit/OutputGuardTests.cpp
    unit/main.cpp
    unit/FullSpeedTests.cpp
    unit/AudioDevicesTests.cpp
    unit/AutomationTests.cpp
    unit/BounceTests.cpp
    unit/BrowserTests.cpp
    unit/FreezeTests.cpp
    unit/KeptSoundTests.cpp
    unit/ProjectFormatTests.cpp
    unit/RecentSongsTests.cpp
    unit/YourVoicesTests.cpp
    unit/ProjectTests.cpp
    unit/TrackCopyTests.cpp
    unit/HarmonyTests.cpp
    unit/RecordingTests.cpp
    unit/SystemAudioTests.cpp
    unit/TakesTests.cpp
    unit/RecoveryAndPeaksTests.cpp
    unit/SafeWriteTests.cpp
    unit/RenderTests.cpp
    unit/InstrumentTests.cpp
    unit/JapaneseInstrumentTests.cpp
    unit/PlayedLevelTests.cpp
    unit/LabelVocalPluginTests.cpp
    unit/ExportTests.cpp
    unit/DemoSongTests.cpp
    unit/DrumSamplerTests.cpp
    unit/SamplerTests.cpp
    unit/EffectsTests.cpp
    unit/FollowTempoTests.cpp
    unit/ClipStretchTests.cpp
    unit/AudioPitchTests.cpp
    unit/PitchEditsTests.cpp
    unit/PitchRenderTests.cpp
    unit/TempoDetectionTests.cpp
    unit/DrumHitTests.cpp
    unit/MelodyTests.cpp
    unit/SliceTests.cpp
    unit/TransientTests.cpp
    unit/WarpMarkerTests.cpp
    unit/ModulationTests.cpp
    unit/SidechainTests.cpp
    unit/PresetsTests.cpp
    unit/SynthSoundTests.cpp
    unit/ArpeggiatorTests.cpp
    unit/ChordsTests.cpp
    unit/CompressorTests.cpp
    unit/DelayFilterTests.cpp
    unit/PluginHostTests.cpp
    unit/SendsTests.cpp
    unit/OutputsTests.cpp
    unit/SongEndTests.cpp
    unit/SungPhrasesTests.cpp
    unit/SongKeyTests.cpp
    unit/SongNotesTests.cpp
    unit/SongPackageTests.cpp
    unit/SongVersionsTests.cpp
    unit/VoiceZipTests.cpp
    unit/UnusedAudioTests.cpp
    unit/MidiControlTests.cpp
    unit/ChannelTests.cpp
    unit/ClipEditsTests.cpp
    unit/AudioQuantizeTests.cpp
    unit/ClipJoinTests.cpp
    unit/MissingFilesTests.cpp
    unit/ClipLoopTests.cpp
    unit/ClipMoveTests.cpp
    unit/RenderJobTests.cpp
    unit/ControllersTests.cpp
    unit/MidiTakesTests.cpp
    unit/TestVoice.cpp
    unit/DiffSingerInputsTests.cpp
    unit/DiffSingerVoiceTests.cpp
    unit/VoiceHostTests.cpp
    unit/AiToolsTests.cpp
    unit/ValueSearchTests.cpp
    unit/AiChatTests.cpp
    unit/AiProviderTests.cpp
    unit/AiMusicTests.cpp
    unit/ArpasingTests.cpp
    unit/TempoTests.cpp
    unit/MarkersTests.cpp
    unit/SectionsTests.cpp
    unit/TrackOrderTests.cpp
    unit/FoldersTests.cpp
    unit/RippleTests.cpp
    unit/EnglishTests.cpp
    unit/VocalTests.cpp
    unit/RenderQueueTests.cpp
    unit/VocalTrackTests.cpp
    unit/SoundDelayTests.cpp
    unit/SoundEditTests.cpp
    unit/ClipVoiceTests.cpp
    unit/TempoMapTests.cpp
    unit/VocalScoreTests.cpp
    unit/EventScriptTests.cpp
    unit/JsonTextTests.cpp
    unit/LinksTests.cpp
    unit/ProblemReportTests.cpp
    unit/UndoHistoryTests.cpp
    unit/VoicePictureTests.cpp
    unit/VoiceTermsTests.cpp
    unit/ScoreImportTests.cpp
    unit/DawProjectTests.cpp
    unit/DawProjectImportTests.cpp
    unit/MidiInputTests.cpp
    unit/MidiCaptureTests.cpp
    unit/LiveToneTests.cpp
    unit/LatencyProbeTests.cpp
    unit/MidiExportTests.cpp
    unit/UiSizeTests.cpp
    unit/VoiceDiagnosis.cpp)

target_include_directories(LabelTests PRIVATE
    "${CMAKE_SOURCE_DIR}/engine"
    "${CMAKE_SOURCE_DIR}/external/tracktion_engine/modules/3rd_party/doctest")

target_compile_definitions(LabelTests PRIVATE
    LABEL_PRODUCT_NAME="LabelTests"
    LABEL_TEST_PARTS=1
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
    # Time-stretch and pitch-shift: Signalsmith Stretch (MIT, header-only, bundled with Tracktion).
    # Without a stretcher Tracktion's Pitch Shift passes audio through unchanged.
    TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1
    LABEL_TEST_PLUGIN_DIR="${CMAKE_CURRENT_BINARY_DIR}/fixtures"
    LABEL_MISBEHAVING_PLUGIN_DIR="${CMAKE_CURRENT_BINARY_DIR}/misbehaving-plugins"
    LABEL_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
    LABEL_AUDIO_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/audio"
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

add_dependencies(LabelTests LabelTestGain_VST3 LabelTestSynth_VST3 LabelTestOctave_VST3 LabelTestDelay_VST3 LabelTestDrums_VST3 LabelTestKey_VST3 LabelTestClap LabelTestCrash_VST3 LabelTestHang_VST3)

# The tests run in parts, side by side (ctest's jobs, CMakePresets.json): most of them wait for
# renders, helpers and timeouts more than they compute. Whole files, dealt out in the order listed
# above. The first part is everything the others don't name, so no test can fall between them. Each
# part has its own data and temporary folders (LABEL_TEST_PART: appFolderName, daw/AppFolders.h).
# Running LabelTests itself still runs them all.
set(label_test_parts 8)
get_target_property(label_test_files LabelTests SOURCES)
list(FILTER label_test_files INCLUDE REGEX "^unit/.*Tests\\.cpp$")
set(at 0)
foreach(file IN LISTS label_test_files)
    math(EXPR part "${at} % ${label_test_parts} + 1")
    math(EXPR at "${at} + 1")
    get_filename_component(name "${file}" NAME)
    list(APPEND label_test_part_${part} "*unit?${name}")
endforeach()
set(label_named_tests)
foreach(part RANGE 2 ${label_test_parts})
    list(APPEND label_named_tests ${label_test_part_${part}})
    list(JOIN label_test_part_${part} "," files)
    add_test(NAME unit-${part} COMMAND LabelTests "--source-file=${files}")
endforeach()
list(JOIN label_named_tests "," files)
add_test(NAME unit-1 COMMAND LabelTests "--source-file-exclude=${files}")
foreach(part RANGE 1 ${label_test_parts})
    set_tests_properties(unit-${part} PROPERTIES ENVIRONMENT "LABEL_TEST_PART=${part}")
endforeach()

if(MSVC)
    target_compile_options(LabelTests PRIVATE /utf-8) # sources are UTF-8 (kana in literals)
endif()

label_ship_lame(LabelTests)
label_ship_plugin_host(LabelTests)
label_ship_voice_host(LabelTests)

# The tiny ONNX models the voice helper's tests run (tools/onnx/make-test-model.py writes them), copied
# next to the test program rather than passed as a compile definition: a new definition would
# recompile every file of LabelTests, JUCE and Tracktion included.
add_custom_target(LabelTests_OnnxFixture ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:LabelTests>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/onnx/add-mul.onnx"
        "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/onnx/speaker-mel.onnx"
        "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/onnx/mel-wave.onnx"
        "$<TARGET_FILE_DIR:LabelTests>"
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
