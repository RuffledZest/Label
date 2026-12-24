#pragma once

#include "dsp/GainReduction.h"
#include "dsp/Modulation.h"

namespace label
{

/** Label's compressor: turns down what is louder than the threshold, by the ratio, in decibels.

    How it works (plain terms): it follows the sound's peaks (both channels as one, so the image
    holds), works out in decibels how far over the threshold they are and how much to take off,
    then moves there at the speed of Attack (more off) or Release (less off). Knee makes the start
    gradual: around the threshold it compresses a little less than the ratio says. Mix lets some of
    the untouched sound through ("parallel" compression). Low cut keeps the bass out of what it
    listens to, so a kick doesn't pump the whole mix; the sound itself keeps its bass.

    (Tracktion's compressor, which older songs have, applies its ratio to the level itself, not to
    its decibels, so its line bends and "4:1" isn't.)

    With a key (daw/Sidechain) it listens to the key track instead. The method is the feed-forward
    one in Giannoulis, Massberg and Reiss, "Digital Dynamic Range Compressor Design", JAES 2012. */
class CompressorEffect final : public ModulationPlugin,
                               public GainReduction
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()  { return "Compressor"; }
    explicit CompressorEffect (te::PluginCreationInfo);
    ~CompressorEffect() override;

    juce::String getName() const override  { return getPluginName(); }
    juce::String getPluginType() override  { return xmlTypeName; }
    /** Its own left and right, then the key's. */
    void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override;

    /** True while a key drives it (saved as the Gate's: daw/Sidechain sets it). */
    juce::CachedValue<bool> listensToKey;

    /** What is taken off a steady level, in dB (0 or below). */
    static float reductionDb (float levelDb, float thresholdDb, float ratioToOne, float kneeDb) noexcept;

private:
    enum Params { threshold, ratio, attack, release, knee, output, mix, lowCut, keyGain };

    void prepareProcessor (const juce::dsp::ProcessSpec&) override;
    void applyParameters() override;
    void resetProcessor() override;
    void process (juce::dsp::ProcessContextReplacing<float>&) override;

    double sampleRate = 48000.0;
    float peak = 0.0f;           // the level, held between a low note's half cycles
    int holdLeft = 0;
    float reduction = 0.0f;      // dB, 0 or below
    std::array<std::array<float, 2>, maxChannels> cut {}; // the low cut's memories
    juce::SmoothedValue<float> makeup, wet;
};

} // namespace label
