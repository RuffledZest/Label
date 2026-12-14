#pragma once

#include "dsp/Modulation.h"

#include <array>

namespace label
{

/** Label's Gate, De-esser and Saturation (mixing step 6), Label's own DSP on the ModulationPlugin
    base (five automatable parameters, so the editor, automation, presets and A/B work with them).
    Audio-thread rules as for the rest: buffers and filters are set up in initialise(); the audio
    thread only computes. Stereo-linked: both channels follow one detector, so the image holds. */

/** A noise gate: lets sound through while it's louder than the threshold, and turns it down by
    the range when it's quieter (so a mic's hiss or spill between phrases goes away).
    Threshold, Attack (how fast it opens), Hold (how long it stays open after the sound drops),
    Release (how fast it closes), Range (how far it closes: -80 dB is shut). It closes 3 dB under
    the threshold rather than at it, so a sound hovering there doesn't chatter. */
class GateEffect final : public ModulationPlugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()  { return "Gate"; }
    explicit GateEffect (te::PluginCreationInfo);
    ~GateEffect() override;

    juce::String getName() const override  { return getPluginName(); }
    juce::String getPluginType() override  { return xmlTypeName; }

private:
    double sampleRate = 48000.0;
    float gain = 1.0f;
    int holdLeft = 0;
    bool open = false;

    void prepareProcessor (const juce::dsp::ProcessSpec&) override;
    void resetProcessor() override;
    void process (juce::dsp::ProcessContextReplacing<float>&) override;
};

/** A de-esser: turns down the sharp "s" and "t" sounds of a voice. The sound above Frequency is
    split off; when it's louder than Threshold it's turned down (up to Range), the rest untouched.
    The split adds back up exactly, so with nothing to turn down the sound is as it was. */
class DeEsserEffect final : public ModulationPlugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()  { return "De-esser"; }
    explicit DeEsserEffect (te::PluginCreationInfo);
    ~DeEsserEffect() override;

    juce::String getName() const override  { return getPluginName(); }
    juce::String getPluginType() override  { return xmlTypeName; }

private:
    /** A second-order high-pass (RBJ cookbook), its coefficients set in place: JUCE's IIR
        filter makes a new coefficients object when its frequency changes (an allocation). */
    struct HighPass
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void set (double sampleRate, double frequency) noexcept;
        float run (float x) noexcept
        {
            const auto y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    double sampleRate = 48000.0;
    std::array<HighPass, 2> highPass;
    float coefficientsFor = 0.0f; // the frequency the filters are set for
    float envelope = 0.0f;

    void prepareProcessor (const juce::dsp::ProcessSpec&) override;
    void resetProcessor() override;
    void process (juce::dsp::ProcessContextReplacing<float>&) override;
};

/** Saturation: drives the sound into a soft curve (tanh), adding warmth and harmonics, as tape or
    a driven valve does. Drive is how hard; Output sets the level after (the curve is scaled so a
    full-scale peak stays full scale). Worked at twice the sample rate, so the new harmonics don't
    fold back as harsh tones; that adds a short delay, reported as latency. */
class SaturationEffect final : public ModulationPlugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()  { return "Saturation"; }
    explicit SaturationEffect (te::PluginCreationInfo);
    ~SaturationEffect() override;

    juce::String getName() const override  { return getPluginName(); }
    juce::String getPluginType() override  { return xmlTypeName; }
    double getLatencySeconds() override;

private:
    double sampleRate = 48000.0;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;

    void prepareProcessor (const juce::dsp::ProcessSpec&) override;
    void resetProcessor() override;
    void process (juce::dsp::ProcessContextReplacing<float>&) override;
};

} // namespace label
