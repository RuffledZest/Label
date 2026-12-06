#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace label::plugin
{

class LabelVocalProcessor;

/** The plugin's window until step 4 puts Label's Vocal Editor in it: the voice and language, notes
    from a MIDI file (button, or drop one on the window), a lyric line for them, and how far
    rendering has got. */
class LabelVocalEditor final : public juce::AudioProcessorEditor,
                               public juce::FileDragAndDropTarget,
                               private juce::Timer
{
public:
    explicit LabelVocalEditor (LabelVocalProcessor&);
    ~LabelVocalEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    void timerCallback() override;
    void refresh();
    void chooseVoice();
    void chooseMidi();
    void importMidi (const juce::File&);

    LabelVocalProcessor& vocal;
    juce::TextButton voiceButton { "Choose voice..." }, midiButton { "Import MIDI..." }, lyricsButton { "Set lyrics" };
    juce::ComboBox languageBox;
    juce::Label voiceLabel, notesLabel, statusLabel, lyricsCaption;
    juce::TextEditor lyricsEditor;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String importProblem;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabelVocalEditor)
};

} // namespace label::plugin
