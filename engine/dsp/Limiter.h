#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "dsp/GainReduction.h"

namespace label
{

namespace te = tracktion::engine;

/** A look-ahead peak limiter: no sample leaves above the ceiling.

    How it works (plain terms): the audio is delayed by 1.5 ms. Meanwhile the
    limiter looks at the *incoming* (not yet heard) samples, so when a peak is
    on its way it has 1.5 ms to turn the gain down smoothly before the peak comes
    out. Afterwards the gain recovers at the release speed. A final clamp at the
    ceiling catches anything the smoothing left over.

    The 1.5 ms delay is reported as latency, so the engine delays other tracks to
    match and everything stays in time.

    Audio-thread rules: buffers are allocated in initialise(); applyToBuffer()
    never allocates, locks or does I/O.
*/
class LimiterPlugin final : public te::Plugin,
                            public GainReduction
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()      { return "Limiter"; }

    explicit LimiterPlugin (te::PluginCreationInfo);
    ~LimiterPlugin() override;

    juce::String getName() const override                   { return getPluginName(); }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getSelectableDescription() override        { return getName(); }
    BusLayout getBusses() const override                    { return BusLayout::singlePassThrough(); }
    double getLatencySeconds() override                     { return lookaheadSeconds; }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override {}
    void reset() override;
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    static constexpr double lookaheadSeconds = 0.0015;

    te::AutomatableParameter::Ptr ceilingParam, releaseParam;

private:
    juce::CachedValue<float> ceilingDb, releaseMs;

    static constexpr int maxChannels = 8;
    juce::AudioBuffer<float> delay;          // maxChannels x lookahead samples (circular)
    std::vector<float> requiredGain;          // per look-ahead slot: gain needed by the sample in that slot
    int lookahead = 1, writePos = 0;
    float gain = 1.0f, releaseCoefficient = 0.0f, attackStep = 0.0f;
    double sampleRate = 48000.0;
};

} // namespace label
