juce_add_gui_app(LabelApp
    PRODUCT_NAME "${LABEL_PRODUCT_name}"
    VERSION "${LABEL_PRODUCT_version}"
    COMPANY_NAME "${LABEL_PRODUCT_company}"
    BUNDLE_ID "${LABEL_PRODUCT_bundleId}"
    NEEDS_WEB_BROWSER TRUE
    NEEDS_WEBVIEW2 TRUE)

target_sources(LabelApp PRIVATE
    app/Main.cpp
    app/MainComponent.cpp
    app/NativeWindow.cpp
    bridge/Bridge.cpp
    bridge/EmbeddedUI.cpp
    daw/Automation.cpp
    daw/DawEngine.cpp
    daw/Effects.cpp
    daw/Exporter.cpp
    daw/Instruments.cpp
    daw/Sends.cpp
    daw/PeakCache.cpp
    daw/PluginLibrary.cpp
    daw/PluginWindows.cpp
    daw/Project.cpp
    daw/ProjectFormat.cpp
    daw/Recording.cpp
    daw/Takes.cpp
    daw/Recovery.cpp
    daw/Session.cpp
    daw/SongEnd.cpp
    dsp/Limiter.cpp
    daw/Vocals.cpp
    vocal/core/VocalNotes.cpp
    vocal/english/English.cpp
    vocal/core/VocalPlugin.cpp
    vocal/core/VocalRenderer.cpp
    vocal/utau/Kana.cpp
    vocal/utau/Phonemizer.cpp
    vocal/utau/Synthesizer.cpp
    vocal/utau/TextEncoding.cpp
    vocal/utau/Voicebank.cpp)

target_include_directories(LabelApp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

target_compile_definitions(LabelApp PRIVATE
    LABEL_PRODUCT_NAME="${LABEL_PRODUCT_name}"
    LABEL_PRODUCT_ID="${LABEL_PRODUCT_id}"
    LABEL_PRODUCT_VERSION="${LABEL_PRODUCT_version}"
    LABEL_PROJECT_EXTENSION="${LABEL_PRODUCT_projectExtension}"
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:LabelApp,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:LabelApp,JUCE_VERSION>"
    JUCE_WEB_BROWSER=1
    JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    # Tracktion Engine
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_PLUGINHOST_VST3=1
    # MP3: export through LAME (cmake/lame, loaded at runtime) and JUCE's own MP3 reader
    # (loudness of exported MP3s, importing MP3s). MP3's patents expired in 2017.
    JUCE_USE_LAME_AUDIO_FORMAT=1
    TRACKTION_ENABLE_LIBLAME=1
    JUCE_USE_MP3AUDIOFORMAT=1
    # ASIO (Windows): Steinberg's SDK headers ship with JUCE (juce_audio_devices/native/asio),
    # used under their GPLv3 option, which fits Label's AGPLv3 (THIRD_PARTY.md).
    JUCE_ASIO=1)

if(LABEL_UI_DEV_SERVER)
    target_compile_definitions(LabelApp PRIVATE LABEL_UI_DEV_SERVER_URL="${LABEL_UI_DEV_SERVER_URL}")
else()
    target_link_libraries(LabelApp PRIVATE LabelUIData)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(LabelApp PRIVATE atomic) # Tracktion Engine needs libatomic on Linux
endif()

if(APPLE)
    target_link_libraries(LabelApp PRIVATE iconv) # Shift-JIS voicebank text (vocal/utau/TextEncoding)
endif()

target_link_libraries(LabelApp
    PRIVATE
        label_world
        LabelEnglishData
        tracktion::tracktion_core
        tracktion::tracktion_engine
        tracktion::tracktion_graph
        juce::juce_audio_utils
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Source files are UTF-8 (the vocal code has Japanese kana in string literals).
if(MSVC)
    target_compile_options(LabelApp PRIVATE /utf-8)
endif()

label_ship_lame(LabelApp)
