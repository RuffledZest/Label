# Test-only VST3 plugins (see TestPlugins.cpp). Built next to the tests, never installed.

function(label_add_test_plugin target name code synth)
    juce_add_plugin(${target}
        PRODUCT_NAME "${name}"
        COMPANY_NAME "Label Tests"
        BUNDLE_ID "com.label.tests.${target}"
        PLUGIN_MANUFACTURER_CODE Lbtt
        PLUGIN_CODE ${code}
        IS_SYNTH ${synth}
        NEEDS_MIDI_INPUT ${synth}
        FORMATS VST3
        COPY_PLUGIN_AFTER_BUILD FALSE)

    target_sources(${target} PRIVATE TestPlugins.cpp)
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        LABEL_TEST_SYNTH=$<IF:$<BOOL:${synth}>,1,0>)
    target_link_libraries(${target} PRIVATE juce::juce_audio_processors juce::juce_audio_utils
                                    PUBLIC juce::juce_recommended_config_flags)
endfunction()

label_add_test_plugin(LabelTestGain "Label Test Gain" Ltg1 FALSE)
label_add_test_plugin(LabelTestSynth "Label Test Synth" Lts1 TRUE)
