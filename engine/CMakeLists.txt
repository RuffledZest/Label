# What a crash note says it comes from (crash/CrashNote.cpp, in Label and its helpers).
set_source_files_properties(crash/CrashNote.cpp PROPERTIES COMPILE_DEFINITIONS "LABEL_CRASH_VERSION=\"${LABEL_PRODUCT_version}\"")

# A Release build's list of its functions and where they are, next to the program: with it,
# tools/package/crash-lookup.mjs reads the notes of an installed Label (which has no symbols).
function(label_write_map target)
    if(MSVC)
        target_link_options(${target} PRIVATE "$<$<CONFIG:Release>:/MAP:$<TARGET_FILE_DIR:${target}>/$<TARGET_FILE_BASE_NAME:${target}>.map>")
    endif()
endfunction()

# The plugin helper: runs one third-party plugin per process, so a crashing plugin can't take
# Label down (engine/isolation, docs/design-plugin-isolation.md). Copied next to Label.
juce_add_gui_app(LabelPluginHost
    PRODUCT_NAME "LabelPluginHost"
    VERSION "${LABEL_PRODUCT_version}"
    COMPANY_NAME "${LABEL_PRODUCT_company}"
    BUNDLE_ID "${LABEL_PRODUCT_bundleId}.pluginhost"
    PLIST_TO_MERGE "<plist><dict><key>LSUIElement</key><true/></dict></plist>")

target_sources(LabelPluginHost PRIVATE isolation/HostMain.cpp app/FullSpeed.cpp isolation/SharedMemory.cpp clap/ClapFormat.cpp crash/CrashNote.cpp)
label_write_map(LabelPluginHost)
if(APPLE)
    target_sources(LabelPluginHost PRIVATE clap/ClapHostView.mm)
endif()
target_include_directories(LabelPluginHost PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(LabelPluginHost PRIVATE
    JUCE_APPLICATION_NAME_STRING="LabelPluginHost"
    JUCE_APPLICATION_VERSION_STRING="${LABEL_PRODUCT_version}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_PLUGINHOST_VST3=1)
target_link_libraries(LabelPluginHost
    PRIVATE
        label_clap
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(LabelPluginHost PRIVATE rt) # shm_open on older glibc
endif()

if(APPLE)
    # Audio Units: macOS's own plugin format (and every Apple effect). Hosted in the helper like
    # VST3 and CLAP (isolation::isIsolatedFormat); Label and the tests turn it on too.
    target_compile_definitions(LabelPluginHost PRIVATE JUCE_PLUGINHOST_AU=1)
    target_link_libraries(LabelPluginHost PRIVATE "-framework CoreAudioKit") # AU editor windows
endif()

if(MSVC)
    target_compile_options(LabelPluginHost PRIVATE /utf-8)
endif()

# Puts the helper where isolation::helperExecutable() looks: next to the executable, or in the
# app bundle's Contents/Helpers on macOS.
function(label_ship_plugin_host target)
    add_dependencies(${target} LabelPluginHost)
    get_target_property(bundle ${target} MACOSX_BUNDLE)
    if(APPLE)
        if(bundle)
            set(where "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Helpers")
        else()
            set(where "$<TARGET_FILE_DIR:${target}>")
        endif()
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${where}"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_BUNDLE_DIR:LabelPluginHost>" "${where}/LabelPluginHost.app"
            VERBATIM)
    else()
        # Both ways round: when the target relinks, and when only the helper was rebuilt (a
        # target that didn't change doesn't run its post-build step, which left a stale helper).
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:LabelPluginHost>" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
        add_custom_target(${target}_PluginHostCopy ALL
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:LabelPluginHost>" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
        add_dependencies(${target}_PluginHostCopy LabelPluginHost)
        add_dependencies(${target} ${target}_PluginHostCopy)
    endif()
endfunction()

# The voice helper: runs DiffSinger voices (M6) in their own process, so a broken or stuck model
# can't take Label down (engine/voicehost, docs/plan-m6.md step 2). No window. Copied next to Label.
juce_add_console_app(LabelVoiceHost
    PRODUCT_NAME "LabelVoiceHost"
    VERSION "${LABEL_PRODUCT_version}"
    COMPANY_NAME "${LABEL_PRODUCT_company}")

target_sources(LabelVoiceHost PRIVATE voicehost/HostMain.cpp app/FullSpeed.cpp crash/CrashNote.cpp voicehost/Onnx.cpp voicehost/Singer.cpp vocal/core/VocalNotes.cpp vocal/diffsinger/Inputs.cpp vocal/diffsinger/Voice.cpp
    vocal/english/Pronounce.cpp # English words a voice's dictionary lacks: CMU (LabelEnglishData)
    vocal/utau/Kana.cpp) # which lyrics are a breath
label_write_map(LabelVoiceHost)
target_include_directories(LabelVoiceHost PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(LabelVoiceHost PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
target_link_libraries(LabelVoiceHost
    PRIVATE
        label_yaml
        label_onnxruntime
        LabelEnglishData
        juce::juce_core
        juce::juce_data_structures
        juce::juce_events
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

if(MSVC)
    target_compile_options(LabelVoiceHost PRIVATE /utf-8)
    # ONNX Runtime loads at the helper's first ORT call, after its telemetry is switched off.
    target_link_options(LabelVoiceHost PRIVATE "/DELAYLOAD:onnxruntime.dll")
    target_link_libraries(LabelVoiceHost PRIVATE delayimp)
elseif(APPLE)
    set_target_properties(LabelVoiceHost PROPERTIES BUILD_RPATH "@executable_path" INSTALL_RPATH "@executable_path")
else()
    set_target_properties(LabelVoiceHost PROPERTIES BUILD_RPATH "$ORIGIN" INSTALL_RPATH "$ORIGIN")
endif()

# LabelMCP: the helper a user's own AI agent starts to use Label's tools (docs/plan-ai.md step 4).
# Speaks MCP on stdin/stdout and passes tool calls to the running Label over a named pipe.
juce_add_console_app(LabelMCP
    PRODUCT_NAME "${LABEL_PRODUCT_name}MCP"
    VERSION "${LABEL_PRODUCT_version}"
    COMPANY_NAME "${LABEL_PRODUCT_company}")

target_sources(LabelMCP PRIVATE mcp/Main.cpp ai/Tools.cpp ai/Music.cpp ai/Harness.cpp ai/SoundReport.cpp)
target_include_directories(LabelMCP PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(LabelMCP PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    LABEL_PRODUCT_NAME="${LABEL_PRODUCT_name}"
    LABEL_PRODUCT_VERSION="${LABEL_PRODUCT_version}")
target_link_libraries(LabelMCP
    PRIVATE
        juce::juce_core
        juce::juce_data_structures
        juce::juce_events
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
if(MSVC)
    target_compile_options(LabelMCP PRIVATE /utf-8)
endif()

# Next to the app (or in its bundle's Contents/Helpers on macOS), where the assistant's settings
# point the user's agent.
function(label_ship_mcp target)
    if(APPLE)
        set(where "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Helpers")
    else()
        set(where "$<TARGET_FILE_DIR:${target}>")
    endif()
    set(copy_all
        COMMAND ${CMAKE_COMMAND} -E make_directory "${where}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:LabelMCP>" "${where}")
    add_custom_command(TARGET ${target} POST_BUILD ${copy_all} VERBATIM)
    add_custom_target(${target}_McpCopy ALL ${copy_all} VERBATIM)
    add_dependencies(${target}_McpCopy LabelMCP)
    add_dependencies(${target} ${target}_McpCopy)
endfunction()

# Puts the voice helper where voicehost::helperExecutable() looks: next to the executable, or in
# the app bundle's Contents/Helpers on macOS. Copied both when the target relinks and when only
# the helper changed (the plugin helper's lesson: a post-build step alone left a stale copy).
function(label_ship_voice_host target)
    if(APPLE)
        get_target_property(bundle ${target} MACOSX_BUNDLE)
        get_target_property(plugin_bundle ${target} BUNDLE)   # a plugin's bundle (.vst3, .component)
        if(bundle OR plugin_bundle)
            set(where "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Helpers")
        else()
            set(where "$<TARGET_FILE_DIR:${target}>")
        endif()
    else()
        set(where "$<TARGET_FILE_DIR:${target}>")
    endif()

    # With it: ONNX Runtime under its run-time name, and its licence and notices.
    list(GET LABEL_ORT_NOTICES 0 ort_licence)
    list(GET LABEL_ORT_NOTICES 1 ort_notices)
    set(copy_all
        COMMAND ${CMAKE_COMMAND} -E make_directory "${where}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:LabelVoiceHost>" "${where}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${LABEL_ORT_RUNTIME}" "${where}/${LABEL_ORT_RUNTIME_NAME}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ort_licence}" "${where}/ONNXRuntime-LICENSE.txt"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ort_notices}" "${where}/ONNXRuntime-ThirdPartyNotices.txt")

    add_custom_command(TARGET ${target} POST_BUILD ${copy_all} VERBATIM)
    add_custom_target(${target}_VoiceHostCopy ALL ${copy_all} VERBATIM)
    add_dependencies(${target}_VoiceHostCopy LabelVoiceHost)
    add_dependencies(${target} ${target}_VoiceHostCopy)
endfunction()

juce_add_gui_app(LabelApp
    PRODUCT_NAME "${LABEL_PRODUCT_name}"
    VERSION "${LABEL_PRODUCT_version}"
    COMPANY_NAME "${LABEL_PRODUCT_company}"
    BUNDLE_ID "${LABEL_PRODUCT_bundleId}"
    # Drawn from tools/package/linux/icon.svg (the installer's is windows/label.ico); the small one
    # is bolder, with less margin, to stay clear on the taskbar.
    ICON_BIG "${CMAKE_SOURCE_DIR}/tools/package/icon-256.png"
    ICON_SMALL "${CMAKE_SOURCE_DIR}/tools/package/icon-32.png"
    NEEDS_WEB_BROWSER TRUE
    NEEDS_WEBVIEW2 TRUE
    # macOS: without a reason in Info.plist (NSMicrophoneUsageDescription) the system never asks
    # for the microphone and recording gets silence. Only the Mac reads these two.
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Label records audio from your microphone or audio interface into your songs.")

include(EngineSources.cmake)

target_sources(LabelApp PRIVATE
    ${LABEL_ENGINE_SOURCES}
    app/Main.cpp
    app/MainComponent.cpp
    app/NativeWindow.cpp
    bridge/Bridge.cpp
    bridge/EmbeddedUI.cpp
    crash/CrashNote.cpp
    daw/DawEngine.cpp
    daw/PluginWindows.cpp
    daw/Session.cpp)

target_include_directories(LabelApp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

# The project's address and its Discord server, for the Help menu's links: on the one file that
# uses them, so changing them doesn't recompile the whole app (JUCE and Tracktion compile inside
# this target).
set_source_files_properties(bridge/Bridge.cpp PROPERTIES
    COMPILE_DEFINITIONS "LABEL_PRODUCT_REPOSITORY=\"${LABEL_PRODUCT_repository}\";LABEL_PRODUCT_COMMUNITY=\"${LABEL_PRODUCT_community}\"")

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
    # Time-stretch and pitch-shift: Signalsmith Stretch (MIT, header-only, bundled with Tracktion).
    # Without a stretcher Tracktion's Pitch Shift passes audio through unchanged.
    TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1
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
    target_compile_definitions(LabelApp PRIVATE JUCE_PLUGINHOST_AU=1) # Audio Units (see LabelPluginHost)
    target_link_libraries(LabelApp PRIVATE "-framework CoreAudioKit")
    target_link_libraries(LabelApp PRIVATE iconv) # Shift-JIS voicebank text (vocal/utau/TextEncoding)
    target_link_libraries(LabelApp PRIVATE "-framework Security") # AI keys in the Keychain (ai/Keys)
endif()

target_link_libraries(LabelApp
    PRIVATE
        label_world
        label_clap
        label_yaml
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
label_write_map(LabelApp)

label_ship_plugin_host(LabelApp)
label_ship_voice_host(LabelApp)
label_ship_mcp(LabelApp)

# ---- Label Vocal: the vocal engine as a plugin for other DAWs (M7, docs/plan-m7.md) ----------
if(LABEL_BUILD_PLUGIN)
    juce_add_plugin(LabelVocal
        PRODUCT_NAME "${LABEL_PRODUCT_name} Vocal"
        VERSION "${LABEL_PRODUCT_version}"
        COMPANY_NAME "${LABEL_PRODUCT_company}"
        BUNDLE_ID "${LABEL_PRODUCT_bundleId}.vocal"
        PLUGIN_MANUFACTURER_CODE Labl
        PLUGIN_CODE LbVo
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        NEEDS_WEB_BROWSER TRUE
        NEEDS_WEBVIEW2 TRUE
        VST3_CATEGORIES Instrument Synth
        FORMATS VST3)

    # The same vocal engine as Label's vocal tracks (render cache, UTAU, DiffSinger via the voice
    # helper), without Tracktion: the plugin is its own small program inside the host.
    target_sources(LabelVocal PRIVATE
        plugin/LabelVocalProcessor.cpp
        plugin/LabelVocalEditor.cpp
        plugin/PluginBridge.cpp
        bridge/EmbeddedUI.cpp
        vocal/core/PhraseSinger.cpp
        vocal/core/RenderQueue.cpp
        vocal/core/VocalNotes.cpp
        vocal/core/VocalRenderer.cpp
        vocal/core/VocalScore.cpp
        vocal/english/English.cpp
        vocal/english/Pronounce.cpp
        vocal/english/Arpasing.cpp
        vocal/diffsinger/Inputs.cpp
        vocal/diffsinger/Voice.cpp
        vocal/utau/Kana.cpp
        vocal/utau/Phonemizer.cpp
        vocal/utau/Synthesizer.cpp
        vocal/utau/TextEncoding.cpp
        vocal/utau/Voicebank.cpp
        voicehost/VoiceHost.cpp)
    target_include_directories(LabelVocal PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    # Its window is Label's UI in a WebView (step 4), built into the plugin as into Label.
    target_compile_definitions(LabelVocal PUBLIC
        LABEL_PRODUCT_NAME="${LABEL_PRODUCT_name}"
        LABEL_PRODUCT_VERSION="${LABEL_PRODUCT_version}"
        JUCE_WEB_BROWSER=1
        JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(LabelVocal
        PRIVATE
            label_world
            label_yaml
            LabelEnglishData
            juce::juce_audio_utils
            juce::juce_gui_extra
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)

    if(MSVC)
        target_compile_options(LabelVocal PRIVATE /utf-8) # sources are UTF-8 (kana in literals)
    endif()
    if(APPLE)
        target_link_libraries(LabelVocal PRIVATE iconv)
    endif()

    # CLAP through clap-juce-extensions (JUCE 8 builds no CLAP itself): target LabelVocal_CLAP.
    clap_juce_extensions_plugin(TARGET LabelVocal
        CLAP_ID "${LABEL_PRODUCT_bundleId}.vocal"
        CLAP_FEATURES instrument synthesizer stereo)

    if(LABEL_UI_DEV_SERVER)
        message(WARNING "Label Vocal's window needs the embedded UI: configure without LABEL_UI_DEV_SERVER to build it.")
    else()
        target_link_libraries(LabelVocal PRIVATE LabelUIData)
    endif()

    # The voice helper (DiffSinger) next to each plugin file: inside the VST3 bundle, beside the
    # .clap (voicehost::helperExecutable looks next to the plugin's own file).
    label_ship_voice_host(LabelVocal_VST3)
    label_ship_voice_host(LabelVocal_CLAP)
endif()
