// Two tiny VST3 plugins used only by the tests, so plugin hosting can be tested on any
// machine (and CI) without third-party plugins:
//   Label Test Gain  - an effect with one "Gain" parameter (dB)
//   Label Test Synth - an instrument that plays a sine for each MIDI note
// Which one is built is chosen by LABEL_TEST_SYNTH (0 or 1).

#include <juce_audio_processors/juce_audio_processors.h>

namespace
{

class TestPlugin final : public juce::AudioProcessor
{
public:
    TestPlugin()
        : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                          #if ! LABEL_TEST_SYNTH
                                           .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                          #endif
                          )
    {
        addParameter (gain = new juce::AudioParameterFloat ({ "gain", 1 }, "Gain", -24.0f, 12.0f, 0.0f));
    }

    const juce::String getName() const override        { return JucePlugin_Name; }
    bool acceptsMidi() const override                   { return LABEL_TEST_SYNTH != 0; }
    bool producesMidi() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 0.0; }
    int getNumPrograms() override                       { return 1; }
    int getCurrentProgram() override                    { return 0; }
    void setCurrentProgram (int) override               {}
    const juce::String getProgramName (int) override    { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool hasEditor() const override                     { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }

    void prepareToPlay (double rate, int) override
    {
        sampleRate = rate;
        phase = 0.0;
        activeNote = -1;
    }

    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const auto g = juce::Decibels::decibelsToGain (gain->get());

       #if LABEL_TEST_SYNTH
        buffer.clear();
        int position = 0;

        for (const auto metadata : midi)
        {
            render (buffer, position, metadata.samplePosition, g);
            position = metadata.samplePosition;
            const auto m = metadata.getMessage();

            if (m.isNoteOn())
                activeNote = m.getNoteNumber();
            else if (m.isNoteOff() && m.getNoteNumber() == activeNote)
                activeNote = -1;
        }

        render (buffer, position, buffer.getNumSamples(), g);
       #else
        juce::ignoreUnused (midi);
        buffer.applyGain (g);
       #endif
    }

    void getStateInformation (juce::MemoryBlock& data) override
    {
        juce::MemoryOutputStream (data, true).writeFloat (gain->get());
    }

    void setStateInformation (const void* data, int size) override
    {
        if (size >= (int) sizeof (float))
            *gain = juce::MemoryInputStream (data, (size_t) size, false).readFloat();
    }

private:
    void render (juce::AudioBuffer<float>& buffer, int from, int to, float g)
    {
        if (activeNote < 0)
            return;

        const auto delta = juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz (activeNote) / sampleRate;

        for (int i = from; i < to; ++i)
        {
            const auto s = (float) std::sin (phase) * 0.25f * g;
            phase += delta;

            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, s);
        }
    }

    juce::AudioParameterFloat* gain = nullptr;
    double sampleRate = 48000.0, phase = 0.0;
    int activeNote = -1;
};

} // namespace

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TestPlugin();
}
