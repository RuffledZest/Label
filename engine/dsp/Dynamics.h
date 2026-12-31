#pragma once

#include "dsp/GainReduction.h"
#include "dsp/Modulation.h"

#include <array>

namespace label
{

/** Label's Gate, De-esser and Saturation (mixing step 6), Label's own DSP on the ModulationPlugin
    base (automatable parameters, so the editor, automation, presets and A/B work with them).
    Audio-thread rules as for the rest: buffers and filters are set up in initialise(); the audio
    thread only computes. Stereo-linked: both channels follow one detector, so the image holds. */

/** A noise gate: lets sound through while it's louder than the threshold, and turns it down by
    the range when it's quieter (so a mic's hiss or spill between phrases goes away).
    Threshold, Attack (how fast it opens), Hold (how long it stays open after the sound drops),
    Release (how fast it closes), Range (how far it closes: -80 dB is shut). It closes 3 dB under
    the threshold rather than at it, so a sound hovering there doesn't chatter.
    With a key (daw/Sidechain), the key track's sound opens and closes it instead of its own: a
    gate on a pad that opens with each kick, or on a bass that plays only with the kick. */
class GateEffect final : public ModulationPlugin,
                         public GainReduction
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()  { return "Gate"; }
    explicit GateEffect (te::PluginCreationInfo);
    ~GateEffect() override;

    juce::String getName() const override  { return getPluginName(); }
    juce::String getPluginType() override  { return xmlTypeName; }
    /** Its own left and right, then the key's. */
    void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override;

    /** True while a key drives it (saved as the Compressor's: daw/Sidechain sets it). */
    juce::CachedValue<bool> listensToKey;

private:
    double sampleRate = 48000.0;
    float gain = 1.0f;
    float detector = 0.0f; // the level, peak-held: a sine's zero crossings mustn't count as quiet
    int holdLeft = 0;
    bool open = false;

    void prepareProcessor (const juce::dsp::ProcessSpec&) override;
    void resetProcessor() override;
    void process (juce::dsp::ProcessContextReplacing<float>&) override;
};

/** A de-esser: turns down the sharp "s" and "t" sounds of a voice. A band around Frequency (about
    an octave and a half wide) is watched; when it's louder than Threshold it's turned down (up to
    Range) and the rest is left alone. It works as a dynamic bell: the sound minus part of the
    band, so with nothing to turn down the sound is exactly as it was, and nothing is ever boosted.
    (A split into "above" and "below" with a simple high-pass doesn't add back up: the "below"
    part keeps most of the treble, so it barely turned the s down.) */
class DeEsserEffect final : public ModulationPlugin,
                            public GainReduction
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()  { return "De-esser"; }
    explicit DeEsserEffect (te::PluginCreationInfo);
    ~DeEsserEffect() override;

    juce::String getName() const override  { return getPluginName(); }
    juce::String getPluginType() override  { return xmlTypeName; }

private:
    /** A second-order band-pass with a 0 dB peak (RBJ cookbook), its coefficients set in place:
        JUCE's IIR filter makes a new coefficients object when its frequency changes (an
        allocation). */
    struct BandPass
    {
        float b0 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void set (double sampleRate, double frequency) noexcept;
        float run (float x) noexcept
        {
            const auto y = b0 * x + z1;
            z1 = -a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    double sampleRate = 48000.0;
    std::array<BandPass, 2> band;
    float coefficientsFor = 0.0f; // the frequency the filters are set for
    float envelope = 0.0f;

    void prepareProcessor (const juce::dsp::ProcessSpec&) override;
    void resetProcessor() override;
    void process (juce::dsp::ProcessContextReplacing<float>&) override;
};

/** Saturation: drives the sound into a soft curve (tanh), adding warmth and harmonics, as tape or
    a driven valve does. Drive is how hard; Output sets the level after. Quiet sound keeps its
    level whatever the Drive (the curve is scaled back by it), so Drive changes the tone and
    squashes the peaks rather than turning everything up. Worked at four times the sample rate, and
    with the curve's mean between two samples rather than its value at one, so the new harmonics
    don't fold back as harsh tones; that adds a short delay, reported as latency. */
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
    /** Drive and Output glide (20 ms) so automating them doesn't step at each block. */
    juce::SmoothedValue<float> drive, output;
    std::array<double, 2> last {}; // each channel's sample before

    void prepareProcessor (const juce::dsp::ProcessSpec&) override;
    void resetProcessor() override;
    void process (juce::dsp::ProcessContextReplacing<float>&) override;
};

} // namespace label
