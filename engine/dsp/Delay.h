#pragma once

#include "dsp/Modulation.h"

namespace label
{

/** A delay: echoes of the sound, in time with the song (a note length) or a set time apart.

    The echoes pass a low cut and a high cut on every turn, so each is duller and thinner than the
    one before, as a tape's are. Ping-pong sends them left and right in turn. A new time (a tempo
    change, a turned knob) fades over from the old one: no click, and no swoop in pitch.

    Audio-thread rules: the memory for the longest delay is made in prepareProcessor. */
class DelayEffect final : public ModulationPlugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()  { return "Delay"; }
    explicit DelayEffect (te::PluginCreationInfo);
    ~DelayEffect() override;

    juce::String getName() const override  { return getPluginName(); }
    juce::String getPluginType() override  { return xmlTypeName; }

    void initialise (const te::PluginInitialisationInfo&) override;
    void applyToBuffer (const te::PluginRenderContext&) override;

    /** The note lengths it can keep to, shortest first: in quarter notes, and their names. */
    struct Note { double quarters; const char* name; };
    static const std::array<Note, 13>& notes();

    static constexpr double longest = 5.0; // seconds

    /** A note's time in seconds; one longer than the longest delay is halved until it fits, which
        keeps it in time. */
    static double noteSeconds (int note, double bpm);

private:
    enum Params { sync, note, time, feedback, lowCut, highCut, pingPong, mix };

    void prepareProcessor (const juce::dsp::ProcessSpec&) override;
    void applyParameters() override;
    void resetProcessor() override;
    void process (juce::dsp::ProcessContextReplacing<float>&) override;

    double wantedSamples() const;
    float read (int channel, double delay) const;

    juce::AudioBuffer<float> memory;
    int writeAt = 0;
    double sampleRate = 44100.0, bpm = 120.0;
    double now = 0.0, next = 0.0;   // the delay in samples, and the one it is fading to
    int fadeLeft = 0, fadeLength = 1;
    std::array<float, maxChannels> low {}, high {};   // the cuts' memories
    float lowStep = 0.0f, highStep = 1.0f;
    juce::SmoothedValue<float> wet, turn;
    std::unique_ptr<tracktion::tempo::Sequence::Position> position;
};

} // namespace label
