#pragma once

#include "dsp/Modulation.h"

namespace label
{

/** A filter: low-pass, high-pass, band-pass or notch, 12 or 24 dB an octave, with resonance.

    A state-variable filter (Andrew Simper's, "Solving the continuous SVF equations using
    trapezoidal integration", Cytomic 2013), which stays steady while its cutoff moves quickly:
    sweeps by hand or by automation don't click. */
class FilterEffect final : public ModulationPlugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()  { return "Filter"; }
    explicit FilterEffect (te::PluginCreationInfo);
    ~FilterEffect() override;

    juce::String getName() const override  { return getPluginName(); }
    juce::String getPluginType() override  { return xmlTypeName; }

private:
    enum Params { kind, cutoff, resonance, slope };
    enum Kind { lowPass, highPass, bandPass, notch };

    void prepareProcessor (const juce::dsp::ProcessSpec&) override;
    void applyParameters() override;
    void resetProcessor() override;
    void process (juce::dsp::ProcessContextReplacing<float>&) override;

    /** One 12 dB stage on one channel. */
    struct Stage
    {
        float a = 0.0f, b = 0.0f;
        float run (float in, float g, float k, Kind);
    };

    std::array<std::array<Stage, 2>, maxChannels> stages;
    double sampleRate = 44100.0;
    juce::SmoothedValue<float> octave, peak; // the cutoff in octaves, and the resonance
    float steep = 0.0f, steepStep = 0.0f;    // how much of the second stage is heard: a fade, not a click
    int current = lowPass, wanted = lowPass;
    float heard = 1.0f;                      // dips to nothing while the kind changes
};

} // namespace label
