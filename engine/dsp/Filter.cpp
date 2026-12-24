#include "dsp/Filter.h"

#include <cmath>

namespace label
{

namespace
{
    juce::String hz (float v)       { return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0f, 2) + " kHz"; }
    juce::String share (float v)    { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
    juce::String kindName (float v) { return juce::StringArray { "Low-pass", "High-pass", "Band-pass", "Notch" }[juce::roundToInt (v)]; }
    juce::String slopeName (float v) { return v >= 0.5f ? "24 dB" : "12 dB"; }
}

const char* FilterEffect::xmlTypeName = "labelFilter";

FilterEffect::FilterEffect (te::PluginCreationInfo info)
    : ModulationPlugin (info, {
          { "kind", "Kind", { 0.0f, 3.0f, 1.0f }, 0.0f, kindName },
          { "cutoff", "Cutoff", { 20.0f, 20000.0f, 0.0f, 0.25f }, 2000.0f, hz },
          { "resonance", "Resonance", { 0.0f, 1.0f }, 0.0f, share },
          { "slope", "Slope", { 0.0f, 1.0f, 1.0f }, 1.0f, slopeName },
      })
{
}

FilterEffect::~FilterEffect()
{
    notifyListenersOfDeletion();
}

void FilterEffect::prepareProcessor (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    octave.reset (sampleRate, 0.02);
    peak.reset (sampleRate, 0.02);
    steepStep = (float) (1.0 / (0.02 * sampleRate));
}

void FilterEffect::applyParameters()
{
    octave.setTargetValue (std::log2 (valueOf (cutoff)));
    peak.setTargetValue (valueOf (resonance));
    wanted = juce::jlimit (0, 3, juce::roundToInt (valueOf (kind)));
}

void FilterEffect::resetProcessor()
{
    stages = {};
    octave.setCurrentAndTargetValue (std::log2 (valueOf (cutoff)));
    peak.setCurrentAndTargetValue (valueOf (resonance));
    steep = valueOf (slope) >= 0.5f ? 1.0f : 0.0f;
    current = wanted;
    heard = 1.0f;
}

float FilterEffect::Stage::run (float in, float g, float k, Kind type)
{
    const auto a1 = 1.0f / (1.0f + g * (g + k));
    const auto v3 = in - b;
    const auto band = a1 * (a + g * v3);
    const auto low = b + g * band;
    a = 2.0f * band - a;
    b = 2.0f * low - b;
    JUCE_UNDENORMALISE (a);
    JUCE_UNDENORMALISE (b);

    switch (type)
    {
        case highPass: return in - k * band - low;
        case bandPass: return k * band; // as loud at its centre whatever the resonance
        case notch:    return in - k * band;
        case lowPass:
        default:       return low;
    }
}

void FilterEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    auto& block = context.getOutputBlock();
    const auto steepTo = valueOf (slope) >= 0.5f ? 1.0f : 0.0f;
    const auto highest = (float) (0.49 * sampleRate);

    for (size_t i = 0; i < block.getNumSamples(); ++i)
    {
        // Another kind: down to nothing, change, and up again, in 20 ms.
        if (current != wanted)
        {
            heard = juce::jmax (0.0f, heard - 2.0f * steepStep);
            if (heard <= 0.0f)
                current = wanted;
        }
        else if (heard < 1.0f)
        {
            heard = juce::jmin (1.0f, heard + 2.0f * steepStep);
        }

        steep = steep < steepTo ? juce::jmin (steepTo, steep + steepStep) : juce::jmax (steepTo, steep - steepStep);

        const auto f = juce::jmin (highest, std::exp2 (octave.getNextValue()));
        const auto g = std::tan (juce::MathConstants<float>::pi * f / (float) sampleRate);
        const auto sharper = std::pow (16.0f, -peak.getNextValue());  // resonance: up to 24 dB at the cutoff
        // 12 dB: one flat stage (Butterworth). 24 dB: two that are flat together. The resonance is
        // in the one that is always there.
        const auto k = (1.41421356f + steep * (0.76536686f - 1.41421356f)) * sharper;
        const auto type = (Kind) current;

        for (size_t ch = 0; ch < stages.size(); ++ch)
        {
            const auto once = stages[ch][0].run (block.getSample ((int) ch, (int) i), g, k, type);
            const auto twice = stages[ch][1].run (once, g, 1.84775907f, type);
            block.setSample ((int) ch, (int) i, heard * (once + steep * (twice - once)));
        }
    }
}

} // namespace label
