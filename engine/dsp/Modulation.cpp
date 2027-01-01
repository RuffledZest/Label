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
    preparedBlock = juce::jmax (1, info.blockSizeSamples);
    prepareProcessor ({ info.sampleRate, (juce::uint32) preparedBlock, (juce::uint32) maxChannels });
    applyParameters();
    resetProcessor();
}

void ModulationPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    for (size_t i = 0; i < values.size(); ++i)
        if (v.hasProperty (values[i]->getPropertyID()))
            *values[i] = (float) v[values[i]->getPropertyID()];
        else
            values[i]->resetToDefault(); // left out because it was at its default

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

    // A key comes in as two more channels (only while one is set: Tracktion gives the effect
    // just its own track's two otherwise).
    const bool keyed = fc.destBuffer->getNumChannels() >= maxChannels * 2;

    // In pieces no longer than the block size the processor was prepared for.
    for (int done = 0; done < fc.bufferNumSamples; done += preparedBlock)
    {
        juce::dsp::AudioBlock<float> block (fc.destBuffer->getArrayOfWritePointers(), (size_t) maxChannels,
                                            (size_t) (fc.bufferStartSample + done),
                                            (size_t) juce::jmin (preparedBlock, fc.bufferNumSamples - done));

        for (int ch = 0; ch < maxChannels; ++ch)
            key[(size_t) ch] = keyed ? fc.destBuffer->getReadPointer (maxChannels + ch, fc.bufferStartSample + done) : nullptr;

        juce::dsp::ProcessContextReplacing<float> context (block);
        applyParameters();
        process (context);
    }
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
          // 0: as songs made before it sound. New ones start wider (daw/Effects).
          { "width", "Width", { 0.0f, 1.0f }, 0.0f, percent },
      })
{
}

ChorusEffect::~ChorusEffect()
{
    notifyListenersOfDeletion();
}

void ChorusEffect::prepareProcessor (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    const auto longestMs = getAutomatableParameters()[2]->getValueRange().getEnd() + maxWobbleMs;
    delay = juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> ((int) std::ceil (longestMs * sampleRate / 1000.0) + 1);
    delay.prepare (spec);
    dryWet.setMixingRule (juce::dsp::DryWetMixingRule::linear);
    dryWet.prepare (spec);
    delays.setSize (maxChannels, (int) spec.maximumBlockSize);
}

void ChorusEffect::applyParameters()
{
    rate.setTargetValue (valueOf (0));
    depth.setTargetValue (valueOf (1));
    delayMs.setTargetValue (valueOf (2));
    for (auto& f : feedback)
        f.setTargetValue (valueOf (3));
    dryWet.setWetMixProportion (valueOf (4));
    width.setTargetValue (valueOf (5));
}

void ChorusEffect::resetProcessor()
{
    for (auto* v : { &rate, &depth, &width, &delayMs, &feedback[0], &feedback[1] })
        v->reset (sampleRate, 0.05);

    rate.setCurrentAndTargetValue (valueOf (0));
    depth.setCurrentAndTargetValue (valueOf (1));
    delayMs.setCurrentAndTargetValue (valueOf (2));
    for (auto& f : feedback)
        f.setCurrentAndTargetValue (valueOf (3));
    width.setCurrentAndTargetValue (valueOf (5));

    fedBack.fill (0.0f);
    phase.reset();
    delay.reset();
    dryWet.reset();
}

void ChorusEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    auto& block = context.getOutputBlock();
    const auto samples = (int) block.getNumSamples();
    auto* left = delays.getWritePointer (0);
    auto* right = delays.getWritePointer (1);
    constexpr auto pi = juce::MathConstants<float>::pi;
    const auto turn = 2.0f * pi / (float) sampleRate;
    const auto samplesPerMs = (float) (sampleRate / 1000.0);

    for (int i = 0; i < samples; ++i)
    {
        const auto at = phase.advance (turn * rate.getNextValue()) - pi;
        const auto wobble = maxWobbleMs * depth.getNextValue();
        const auto centre = delayMs.getNextValue();
        const auto apart = width.getNextValue();

        left[i] = juce::jmax (1.0f, centre + wobble * std::sin (at)) * samplesPerMs;
        right[i] = apart > 0.0f ? juce::jmax (1.0f, centre + wobble * std::sin (at - apart * pi)) * samplesPerMs : left[i];
    }

    dryWet.pushDrySamples (context.getInputBlock());

    for (int ch = 0; ch < maxChannels; ++ch)
    {
        auto* sound = block.getChannelPointer ((size_t) ch);
        const auto* late = delays.getReadPointer (ch);
        auto& last = fedBack[(size_t) ch];

        for (int i = 0; i < samples; ++i)
        {
            delay.pushSample (ch, sound[i] - last);
            delay.setDelay (late[i]);
            sound[i] = delay.popSample (ch);
            last = sound[i] * feedback[(size_t) ch].getNextValue();
        }
    }

    dryWet.mixWetSamples (block);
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

void PhaserEffect::applyParameters()
{
    phaser.setRate (valueOf (0));
    phaser.setDepth (valueOf (1));
    phaser.setCentreFrequency (valueOf (2));
    phaser.setFeedback (valueOf (3));
    phaser.setMix (valueOf (4));
}

} // namespace label
