// Two tiny VST3 plugins used only by the tests, so plugin hosting can be tested on any
// machine (and CI) without third-party plugins:
//   Label Test Gain  - an effect with one "Gain" parameter (dB)
//   Label Test Synth - an instrument that plays a sine for each MIDI note
//   Label Test Octave - an effect that passes audio through and sends every MIDI note it gets
//                       out an octave higher (a plugin that sends MIDI out)
//   Label Test Delay - an effect that holds its sound back by delaySamples and reports that as
//                      its latency (latency compensation must line it up again)
// Which one is built is chosen by LABEL_TEST_SYNTH, LABEL_TEST_OCTAVE and LABEL_TEST_DELAY (0 or 1); see
// tests/fixtures/misbehaving for ones that crash or hang (LABEL_TEST_MISBEHAVE).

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
    bool acceptsMidi() const override                   { return LABEL_TEST_SYNTH != 0 || LABEL_TEST_OCTAVE != 0; }
    bool producesMidi() const override                  { return LABEL_TEST_OCTAVE != 0; }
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
       #if LABEL_TEST_DELAY
        delayLine.setSize (2, delaySamples);
        delayLine.clear();
        delayAt = 0;
        setLatencySamples (delaySamples);
       #endif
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
       #elif LABEL_TEST_OCTAVE
        juce::MidiBuffer up;

        for (const auto metadata : midi)
        {
            auto m = metadata.getMessage();

            if (m.isNoteOnOrOff())
                m.setNoteNumber (juce::jmin (127, m.getNoteNumber() + 12));

            up.addEvent (m, metadata.samplePosition);
        }

        midi.swapWith (up);
        buffer.applyGain (g);
       #elif LABEL_TEST_DELAY
        juce::ignoreUnused (midi);

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            {
                auto& held = delayLine.getWritePointer (juce::jmin (ch, 1))[delayAt];
                const auto in = buffer.getSample (ch, i);
                buffer.setSample (ch, i, held * g);
                held = in;
            }

            delayAt = (delayAt + 1) % delaySamples;
        }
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
   #if LABEL_TEST_DELAY
    static constexpr int delaySamples = 300;   // not a multiple of any block size
    juce::AudioBuffer<float> delayLine;
    int delayAt = 0;
   #endif
    double sampleRate = 48000.0, phase = 0.0;
    int activeNote = -1;
};

} // namespace

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
   #if LABEL_TEST_MISBEHAVE == 1
    volatile int* nowhere = nullptr; // as a buggy plugin would
    *nowhere = 1;
   #elif LABEL_TEST_MISBEHAVE == 2
    for (;;)
        juce::Thread::sleep (1000);
   #endif

    return new TestPlugin();
}
