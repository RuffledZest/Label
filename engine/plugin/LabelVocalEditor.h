#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace label::plugin
{

class LabelVocalProcessor;

/** The plugin's window until step 4 puts Label's Vocal Editor in it: which voice sings, a button
    to choose one, and how far rendering has got. */
class LabelVocalEditor final : public juce::AudioProcessorEditor,
                               private juce::Timer
{
public:
    explicit LabelVocalEditor (LabelVocalProcessor&);
    ~LabelVocalEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void chooseVoice();

    LabelVocalProcessor& vocal;
    juce::TextButton chooseButton { "Choose voice..." };
    juce::Label voiceLabel, statusLabel;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabelVocalEditor)
};

} // namespace label::plugin
