#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace label::plugin
{

/**
    "Label Vocal": Label's vocal engine as an instrument plugin for other DAWs (M7, docs/plan-m7.md).
    The notes, lyrics and voice live inside the plugin (its own Vocal Editor) and are saved with the
    host's project; the plugin plays its rendered phrases in time with the host's playhead.

    Step 1 so far: the plugin builds as VST3 and CLAP, loads in a host, follows the host's playhead
    and plays silence. Singing a test phrase comes next.
*/
class LabelVocalProcessor final : public juce::AudioProcessor
{
public:
    LabelVocalProcessor();

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }

    const juce::String getName() const override         { return JucePlugin_Name; }
    bool acceptsMidi() const override                   { return true; }
    bool producesMidi() const override                  { return false; }
    bool isMidiEffect() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 0.0; }

    int getNumPrograms() override                       { return 1; }
    int getCurrentProgram() override                    { return 0; }
    void setCurrentProgram (int) override               {}
    const juce::String getProgramName (int) override    { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    /** The plugin's state as saved in the host's project: versioned like project.json. */
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static constexpr int stateVersion = 1;

    /** Where the host's playhead was at the last block (seconds), or -1 if the host gave none. */
    double lastHostSeconds() const noexcept             { return hostSeconds.load(); }

private:
    std::atomic<double> hostSeconds { -1.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabelVocalProcessor)
};

} // namespace label::plugin
