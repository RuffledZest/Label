#include "dsp/ChannelInput.h"

namespace label
{

const char* ChannelInputPlugin::xmlTypeName = "labelChannelInput";

ChannelInputPlugin::ChannelInputPlugin (te::PluginCreationInfo info)
    : te::Plugin (info)
{
    auto* um = getUndoManager();
    trimDb.referTo (state, "trim", um, 0.0f);
    invert.referTo (state, "invert", um, false);

    trimParam = addParam ("trim", TRANS ("Trim"), { minTrimDb, maxTrimDb },
                          [] (float v) { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB"; },
                          [] (const juce::String& s) { return s.getFloatValue(); });
    trimParam->attachToCurrentValue (trimDb);
}

ChannelInputPlugin::~ChannelInputPlugin()
{
    notifyListenersOfDeletion();
    trimParam->detachFromCurrentValue();
}

void ChannelInputPlugin::initialise (const te::PluginInitialisationInfo&)
{
    reset();
}

void ChannelInputPlugin::reset()
{
    lastGain = juce::Decibels::decibelsToGain (trimParam->getCurrentValue()) * (invert.get() ? -1.0f : 1.0f);
}

void ChannelInputPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, trimDb, invert);

    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void ChannelInputPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;

    // invert is a CachedValue: reading it is a plain member read (it is updated on the message
    // thread); a torn read of a bool can't happen.
    const auto target = juce::Decibels::decibelsToGain (trimParam->getCurrentValue()) * (invert.get() ? -1.0f : 1.0f);
    auto& buffer = *fc.destBuffer;

    if (target == lastGain)
    {
        if (target != 1.0f)
            buffer.applyGain (fc.bufferStartSample, fc.bufferNumSamples, target);
        return;
    }

    // A ramp over this block (through zero when the polarity flips): no click.
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        buffer.applyGainRamp (ch, fc.bufferStartSample, fc.bufferNumSamples, lastGain, target);

    lastGain = target;
}

} // namespace label
