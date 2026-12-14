#include "dsp/Modulation.h"

namespace label
{

namespace
{
    juce::String hz (float v)      { return juce::String (v, v < 1.0f ? 2 : 1) + " Hz"; }
    juce::String percent (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
    juce::String ms (float v)      { return juce::String (v, 1) + " ms"; }

    /** Feedback from -95% to +95% (past that it rings on by itself). */
    juce::String signedPercent (float v) { return (v > 0.0f ? "+" : "") + percent (v); }
}

ModulationPlugin::ModulationPlugin (te::PluginCreationInfo info, const std::vector<Param>& list)
    : te::Plugin (info)
{
    auto* um = getUndoManager();

    for (const auto& p : list)
    {
        auto& value = *values.emplace_back (std::make_unique<juce::CachedValue<float>>());
        value.referTo (state, p.id, um, p.byDefault);

        auto text = p.text;
        auto param = addParam (p.id, TRANS (p.name), p.range,
                               [text] (float v) { return text (v); },
                               [] (const juce::String& s) { return s.getFloatValue(); });
        param->attachToCurrentValue (value);
        params.push_back (param);
    }
}

ModulationPlugin::~ModulationPlugin()
{
    for (auto& p : params)
        p->detachFromCurrentValue();
}

void ModulationPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    prepareProcessor ({ info.sampleRate, (juce::uint32) juce::jmax (1, info.blockSizeSamples), (juce::uint32) maxChannels });
    resetProcessor();
}

void ModulationPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    for (size_t i = 0; i < values.size(); ++i)
        if (v.hasProperty (values[i]->getPropertyID()))
            *values[i] = (float) v[values[i]->getPropertyID()];

    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void ModulationPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;

    // A stereo effect: the first two channels. (Tracktion gives a track's effects two; JUCE's
    // processors want exactly the channels they were prepared for, so anything else passes.)
    if (fc.destBuffer->getNumChannels() < maxChannels)
        return;

    juce::dsp::AudioBlock<float> block (fc.destBuffer->getArrayOfWritePointers(), (size_t) maxChannels,
                                        (size_t) fc.bufferStartSample, (size_t) fc.bufferNumSamples);
    juce::dsp::ProcessContextReplacing<float> context (block);
    process (context);
}

//==============================================================================
const char* ChorusEffect::xmlTypeName = "labelChorus";

ChorusEffect::ChorusEffect (te::PluginCreationInfo info)
    : ModulationPlugin (info, {
          { "rate", "Rate", { 0.05f, 5.0f, 0.0f, 0.5f }, 0.8f, hz },
          { "depth", "Depth", { 0.0f, 1.0f }, 0.3f, percent },
          { "delay", "Delay", { 1.0f, 30.0f, 0.0f, 0.5f }, 7.0f, ms },
          { "feedback", "Feedback", { -0.95f, 0.95f }, 0.0f, signedPercent },
          { "mix", "Mix", { 0.0f, 1.0f }, 0.5f, percent },
      })
{
}

ChorusEffect::~ChorusEffect()
{
    notifyListenersOfDeletion();
}

void ChorusEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    chorus.setRate (valueOf (0));
    chorus.setDepth (valueOf (1));
    chorus.setCentreDelay (valueOf (2));
    chorus.setFeedback (valueOf (3));
    chorus.setMix (valueOf (4));
    chorus.process (context);
}

//==============================================================================
const char* PhaserEffect::xmlTypeName = "labelPhaser";

PhaserEffect::PhaserEffect (te::PluginCreationInfo info)
    : ModulationPlugin (info, {
          { "rate", "Rate", { 0.05f, 5.0f, 0.0f, 0.5f }, 0.5f, hz },
          { "depth", "Depth", { 0.0f, 1.0f }, 0.6f, percent },
          { "centre", "Centre", { 100.0f, 4000.0f, 0.0f, 0.3f }, 1000.0f, hz },
          { "feedback", "Feedback", { -0.95f, 0.95f }, 0.4f, signedPercent },
          { "mix", "Mix", { 0.0f, 1.0f }, 0.5f, percent },
      })
{
}

PhaserEffect::~PhaserEffect()
{
    notifyListenersOfDeletion();
}

void PhaserEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    phaser.setRate (valueOf (0));
    phaser.setDepth (valueOf (1));
    phaser.setCentreFrequency (valueOf (2));
    phaser.setFeedback (valueOf (3));
    phaser.setMix (valueOf (4));
    phaser.process (context);
}

} // namespace label
