#include "dsp/Compressor.h"

#include <cmath>

namespace label
{

namespace
{
    juce::String db (float v)       { return juce::String (v, 1) + " dB"; }
    juce::String ms (float v)       { return (v < 10.0f ? juce::String (v, 1) : juce::String (juce::roundToInt (v))) + " ms"; }
    juce::String toOne (float v)    { return juce::String (v, v < 10.0f ? 1 : 0) + " : 1"; }
    juce::String share (float v)    { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
    juce::String cutHz (float v)    { return v <= 20.0f ? juce::String ("Off") : juce::String (juce::roundToInt (v)) + " Hz"; }

    /** How much of the old value stays each sample, for a time in milliseconds. */
    float coefficient (double milliseconds, double sampleRate)
    {
        return (float) std::exp (-1.0 / juce::jmax (1.0, milliseconds * 0.001 * sampleRate));
    }
}

const char* CompressorEffect::xmlTypeName = "labelCompressor";

CompressorEffect::CompressorEffect (te::PluginCreationInfo info)
    : ModulationPlugin (info, {
          { "threshold", "Threshold", { -60.0f, 0.0f }, -18.0f, db },
          { "ratio", "Ratio", { 1.0f, 20.0f, 0.0f, 0.4f }, 4.0f, toOne },
          { "attack", "Attack", { 0.1f, 200.0f, 0.0f, 0.4f }, 10.0f, ms },
          { "release", "Release", { 10.0f, 1000.0f, 0.0f, 0.4f }, 120.0f, ms },
          { "knee", "Knee", { 0.0f, 24.0f }, 6.0f, db },
          { "output", "Output", { -12.0f, 24.0f }, 0.0f, db },
          { "mix", "Mix", { 0.0f, 1.0f }, 1.0f, share },
          { "lowCut", "Low cut", { 20.0f, 500.0f, 0.0f, 0.5f }, 20.0f, cutHz },
          { "keyGain", "Key gain", { -24.0f, 24.0f }, 0.0f, db },
      })
{
    listensToKey.referTo (state, te::IDs::sidechainTrigger, getUndoManager(), false);
}

CompressorEffect::~CompressorEffect()
{
    notifyListenersOfDeletion();
}

void CompressorEffect::getChannelNames (juce::StringArray* ins, juce::StringArray* outs)
{
    ModulationPlugin::getChannelNames (ins, outs);

    if (ins != nullptr)
    {
        ins->add (TRANS ("Key Left"));
        ins->add (TRANS ("Key Right"));
    }
}

float CompressorEffect::reductionDb (float levelDb, float thresholdDb, float ratioToOne, float kneeDb) noexcept
{
    const auto over = levelDb - thresholdDb;
    const auto slope = 1.0f / juce::jmax (1.0f, ratioToOne) - 1.0f;

    if (2.0f * over <= -kneeDb)
        return 0.0f;
    if (2.0f * over < kneeDb)
        return slope * juce::square (over + 0.5f * kneeDb) / (2.0f * kneeDb);
    return slope * over;
}

void CompressorEffect::prepareProcessor (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    makeup.reset (sampleRate, 0.02);
    wet.reset (sampleRate, 0.02);
}

void CompressorEffect::applyParameters()
{
    makeup.setTargetValue (juce::Decibels::decibelsToGain (valueOf (output)));
    wet.setTargetValue (valueOf (mix));
}

void CompressorEffect::resetProcessor()
{
    peak = 0.0f;
    holdLeft = 0;
    reduction = 0.0f;
    cut = {};
    makeup.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (valueOf (output)));
    wet.setCurrentAndTargetValue (valueOf (mix));
}

void CompressorEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    auto& block = context.getOutputBlock();
    const auto samples = (int) block.getNumSamples();
    float* const sound[] = { block.getChannelPointer (0), block.getChannelPointer (1) };

    const auto over = valueOf (threshold), by = valueOf (ratio), gradual = valueOf (knee);
    const auto down = coefficient (valueOf (attack), sampleRate), up = coefficient (valueOf (release), sampleRate);
    // A peak is held for 10 ms (a 50 Hz half cycle), then let go: between a low note's peaks the
    // level doesn't fall, so it isn't compressed in time with its own wave.
    const auto fall = coefficient (20.0, sampleRate);
    const auto hold = (int) (0.01 * sampleRate);
    const auto cutStep = valueOf (lowCut) <= 20.0f ? 0.0f : 1.0f - (float) std::exp (-juce::MathConstants<double>::twoPi * valueOf (lowCut) / sampleRate);

    const float* key[] = { keyChannel (0), keyChannel (1) };
    const bool keyed = listensToKey.get() && key[0] != nullptr && key[1] != nullptr;
    const auto louder = keyed ? juce::Decibels::decibelsToGain (valueOf (keyGain)) : 1.0f;
    auto lowest = 1.0f;

    for (int i = 0; i < samples; ++i)
    {
        float heard = 0.0f;
        for (size_t ch = 0; ch < cut.size(); ++ch)
        {
            auto x = louder * (keyed ? key[ch][i] : sound[ch][i]);
            for (auto& low : cut[ch])
            {
                low += cutStep * (x - low);
                JUCE_UNDENORMALISE (low);
                x -= low;
            }
            heard = juce::jmax (heard, std::abs (x));
        }

        if (heard >= peak)
        {
            peak = heard;
            holdLeft = hold;
        }
        else if (holdLeft > 0)
            --holdLeft;
        else
            peak *= fall;

        const auto wanted = reductionDb (juce::Decibels::gainToDecibels (peak, -120.0f), over, by, gradual);
        reduction = wanted + (reduction - wanted) * (wanted < reduction ? down : up);

        const auto gain = juce::Decibels::decibelsToGain (reduction, -120.0f);
        lowest = juce::jmin (lowest, gain);
        const auto part = wet.getNextValue();
        const auto total = 1.0f + part * (gain * makeup.getNextValue() - 1.0f);

        for (auto* channel : sound)
            channel[i] *= total;
    }

    noteGain (lowest);
}

} // namespace label
