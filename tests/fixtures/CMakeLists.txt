# Test-only VST3 plugins (see TestPlugins.cpp). Built next to the tests, never installed.

# misbehave (optional): 1 crashes and 2 hangs when the plugin's code is asked for a plugin, as a
# buggy plugin can while a host scans it. Those are built without a VST3 manifest (moduleinfo.json:
# making one runs the plugin), so scanning has to load their code.
# octave (optional): a MIDI effect that sends every note it gets out an octave higher.
# delay (optional): an effect that holds its sound back and reports that as its latency.
# buses (optional): more than a stereo main bus: a drum machine with outputs of its own for its snare
# and rim (synth), or a mono effect with a sidechain input.
function(label_add_test_plugin target name code synth)
    set(misbehave 0)
    if(ARGC GREATER 4)
        set(misbehave ${ARGV4})
    endif()
    set(octave FALSE)
    if(ARGC GREATER 5)
        set(octave ${ARGV5})
    endif()
    set(delay FALSE)
    if(ARGC GREATER 6)
        set(delay ${ARGV6})
    endif()
    set(buses FALSE)
    if(ARGC GREATER 7)
        set(buses ${ARGV7})
    endif()
    if(synth OR octave)
        set(midiIn TRUE)
    else()
        set(midiIn FALSE)
    endif()
    if(misbehave)
        set(manifest FALSE)
    else()
        set(manifest TRUE)
    endif()

    juce_add_plugin(${target}
        PRODUCT_NAME "${name}"
        COMPANY_NAME "Label Tests"
        BUNDLE_ID "com.label.tests.${target}"
        PLUGIN_MANUFACTURER_CODE Lbtt
        PLUGIN_CODE ${code}
        IS_SYNTH ${synth}
        NEEDS_MIDI_INPUT ${midiIn}
        NEEDS_MIDI_OUTPUT ${octave}
        FORMATS VST3
        VST3_AUTO_MANIFEST ${manifest}
        COPY_PLUGIN_AFTER_BUILD FALSE)

    target_sources(${target} PRIVATE ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/TestPlugins.cpp)
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        LABEL_TEST_SYNTH=$<IF:$<BOOL:${synth}>,1,0>
        LABEL_TEST_MISBEHAVE=${misbehave}
        LABEL_TEST_OCTAVE=$<IF:$<BOOL:${octave}>,1,0>
        LABEL_TEST_DELAY=$<IF:$<BOOL:${delay}>,1,0>
        LABEL_TEST_BUSES=$<IF:$<BOOL:${buses}>,1,0>)
    target_link_libraries(${target} PRIVATE juce::juce_audio_processors juce::juce_audio_utils
                                    PUBLIC juce::juce_recommended_config_flags)
endfunction()

label_add_test_plugin(LabelTestGain "Label Test Gain" Ltg1 FALSE)
label_add_test_plugin(LabelTestSynth "Label Test Synth" Lts1 TRUE)
label_add_test_plugin(LabelTestOctave "Label Test Octave" Lto1 FALSE 0 TRUE)
label_add_test_plugin(LabelTestDelay "Label Test Delay" Ltd1 FALSE 0 FALSE TRUE)
label_add_test_plugin(LabelTestDrums "Label Test Drums" Ltr1 TRUE 0 FALSE FALSE TRUE)
label_add_test_plugin(LabelTestKey "Label Test Key" Ltk1 FALSE 0 FALSE FALSE TRUE)

# "Label Test CLAP": a .clap with a test gain, synth and octave note effect (clap/TestClap.cpp).
add_library(LabelTestClap MODULE clap/TestClap.cpp)
target_link_libraries(LabelTestClap PRIVATE label_clap)
set_target_properties(LabelTestClap PROPERTIES
    OUTPUT_NAME "Label Test CLAP"
    PREFIX ""
    SUFFIX ".clap"
    # Next to the test VST3s ($<0:> keeps multi-config generators from adding Debug/).
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/LabelTestClap$<0:>")
if(APPLE)
    set_target_properties(LabelTestClap PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION clap SUFFIX "")
endif()
