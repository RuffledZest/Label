// Two tiny VST3 plugins used only by the tests, so plugin hosting can be tested on any
// machine (and CI) without third-party plugins:
//   Label Test Gain  - an effect with one "Gain" parameter (dB)
//   Label Test Synth - an instrument that plays a sine for each MIDI note; the lowest one (note 0, too low
//                      to hear) takes it longer to play than it lasts, as a plugin too heavy for the PC does
//   Label Test Octave - an effect that passes audio through and sends every MIDI note it gets
//                       out an octave higher (a plugin that sends MIDI out)
//   Label Test Delay - an effect that holds its sound back by delaySamples and reports that as
//                      its latency (latency compensation must line it up again)
//   Label Test Drums - an instrument with three outputs: note 38 (snare) plays on the second one and
//                      note 37 (rim) on the third, which is mono; the others on the first
//   Label Test Key   - a mono effect that adds what its sidechain input gets
// Which one is built is chosen by LABEL_TEST_SYNTH, _OCTAVE, _DELAY and _BUSES (0 or 1); see
// tests/fixtures/misbehaving for ones that crash or hang (LABEL_TEST_MISBEHAVE).

#include <juce_audio_processors/juce_audio_processors.h>

namespace
{

class TestPlugin final : public juce::AudioProcessor
{
public:
    TestPlugin()
       #if LABEL_TEST_BUSES && LABEL_TEST_SYNTH
        : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Snare", juce::AudioChannelSet::stereo(), false)
                                           .withOutput ("Rim", juce::AudioChannelSet::mono(), false))
       #elif LABEL_TEST_BUSES
        : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::mono(), true)
                                           .withInput ("Input", juce::AudioChannelSet::mono(), true)
                                           .withInput ("Sidechain", juce::AudioChannelSet::mono(), false))
       #else
        : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                          #if ! LABEL_TEST_SYNTH
                                           .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                          #endif
                          )
       #endif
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
        const auto started = juce::Time::getMillisecondCounterHiRes();
        buffer.clear();
        int position = 0;

        for (const auto metadata : midi)
        {
            render (buffer, position, metadata.samplePosition, g);
            position = metadata.samplePosition;
            const auto m = metadata.getMessage();

            if (m.isNoteOn())
                activeNote = m.getNoteNumber();
            else if ((m.isNoteOff() && m.getNoteNumber() == activeNote) || (activeNote == 0 && (m.isAllNotesOff() || m.isAllSoundOff())))
                activeNote = -1;
        }

        render (buffer, position, buffer.getNumSamples(), g);

        if (activeNote == 0)
            while (juce::Time::getMillisecondCounterHiRes() - started < 1300.0 * buffer.getNumSamples() / sampleRate) {}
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
       #elif LABEL_TEST_BUSES
        juce::ignoreUnused (midi);
        if (buffer.getNumChannels() > 1)
            buffer.addFrom (0, 0, buffer, 1, 0, buffer.getNumSamples());
        buffer.applyGain (g);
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

           #if LABEL_TEST_BUSES
            const int first = activeNote == 38 ? 2 : activeNote == 37 ? 4 : 0;
            for (int ch = first; ch < juce::jmin (first == 4 ? 5 : first + 2, buffer.getNumChannels()); ++ch)
                buffer.setSample (ch, i, s);
           #else
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, s);
           #endif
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
