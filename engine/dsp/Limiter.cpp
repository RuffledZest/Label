#include "dsp/Limiter.h"

namespace label
{

const char* LimiterPlugin::xmlTypeName = "labelLimiter";

LimiterPlugin::LimiterPlugin (te::PluginCreationInfo info)
    : te::Plugin (info)
{
    auto* um = getUndoManager();
    ceilingDb.referTo (state, "ceiling", um, -1.0f);
    releaseMs.referTo (state, "release", um, 120.0f);

    ceilingParam = addParam ("ceiling", TRANS ("Ceiling"), { -12.0f, 0.0f },
                             [] (float v) { return juce::String (v, 1) + " dB"; },
                             [] (const juce::String& s) { return s.getFloatValue(); });
    releaseParam = addParam ("release", TRANS ("Release"), { 10.0f, 1000.0f },
                             [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; },
                             [] (const juce::String& s) { return s.getFloatValue(); });

    ceilingParam->attachToCurrentValue (ceilingDb);
    releaseParam->attachToCurrentValue (releaseMs);
}

LimiterPlugin::~LimiterPlugin()
{
    notifyListenersOfDeletion();
    ceilingParam->detachFromCurrentValue();
    releaseParam->detachFromCurrentValue();
}

void LimiterPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    lookahead = std::max (1, (int) std::round (lookaheadSeconds * sampleRate));
    delay.setSize (maxChannels, lookahead);
    requiredGain.assign ((size_t) lookahead, 1.0f);
    reset();
}

void LimiterPlugin::reset()
{
    delay.clear();
    std::fill (requiredGain.begin(), requiredGain.end(), 1.0f);
    writePos = 0;
    gain = 1.0f;
}

void LimiterPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, ceilingDb, releaseMs);

    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void LimiterPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || requiredGain.empty())
        return;

    auto& buffer = *fc.destBuffer;
    const auto numChannels = std::min (buffer.getNumChannels(), maxChannels);
    const auto ceiling = juce::Decibels::decibelsToGain (ceilingParam->getCurrentValue());

    auto lowest = 1.0f;

    // Release: back to unity within the release time (to about -60 dB of the reduction).
    releaseCoefficient = (float) std::exp (-6.9 / (releaseParam->getCurrentValue() * 0.001 * sampleRate));

    for (int i = fc.bufferStartSample; i < fc.bufferStartSample + fc.bufferNumSamples; ++i)
    {
        // 1. Look at the incoming sample: what gain will it need when it comes out?
        float peak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            peak = std::max (peak, std::abs (buffer.getSample (ch, i)));

        // 2. The gain must be at or below every requirement inside the look-ahead window, so that each
        //    peak is already handled when it leaves the delay. The sample leaving now still counts: its
        //    slot is the one the incoming sample takes, so its requirement is read before it goes.
        float target = requiredGain[(size_t) writePos];
        requiredGain[(size_t) writePos] = peak > ceiling ? ceiling / peak : 1.0f;

        for (auto g : requiredGain)
            target = std::min (target, g);

        // Glide down over the look-ahead time (no clicks); recover at the release speed.
        if (target < gain)
            gain = std::max (target, gain - (1.0f - target) / (float) lookahead * 2.0f);
        else
            gain = target + (gain - target) * releaseCoefficient;

        lowest = std::min (lowest, gain);

        // 3. Swap the incoming sample into the delay line and output the delayed one.
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto in = buffer.getSample (ch, i);
            const auto delayed = delay.getSample (ch, writePos);
            delay.setSample (ch, writePos, in);
            buffer.setSample (ch, i, juce::jlimit (-ceiling, ceiling, delayed * gain)); // final safety clamp
        }

        writePos = (writePos + 1) % lookahead;
    }

    noteGain (lowest);
}

} // namespace label
