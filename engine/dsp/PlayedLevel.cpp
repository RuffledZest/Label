#include "dsp/PlayedLevel.h"

namespace label
{

namespace
{
    const juce::Identifier ignoredProperty ("labelIgnoresPlayedLevel");
}

void PlayedLevel::setIgnored (te::Edit& edit, bool ignored)
{
    if (ignored)
        edit.state.setProperty (ignoredProperty, true, nullptr);
    else
        edit.state.removeProperty (ignoredProperty, nullptr);
}

bool PlayedLevel::isIgnored (const te::Edit& edit)
{
    return (bool) edit.state[ignoredProperty];
}

void PlayedLevel::prepare (double sampleRate, const te::Edit& edit, Hears hears)
{
    on = ! isIgnored (edit);
    hearsExpression = hears == Hears::both;
    rate = sampleRate;
    gain.reset (sampleRate, 0.02);
    gain.setCurrentAndTargetValue (target());
    snap = true;
}

float PlayedLevel::target() const noexcept
{
    const auto share = ((float) volume / 100.0f) * (hearsExpression ? (float) expression / 127.0f : 1.0f);
    return share * share;
}

void PlayedLevel::hear (const juce::MidiMessage& m) noexcept
{
    if (m.isControllerOfType (7))
    {
        volume = m.getControllerValue();
        volumeStale = false;
    }
    else if (m.isControllerOfType (11))
    {
        expression = m.getControllerValue();
        expressionStale = false;
    }
    else if (m.isNoteOn() && snap)
    {
        // The first note since playback started or jumped: it has its level at once, not a glide from the last.
        if (volumeStale)
            volume = 100;
        if (expressionStale)
            expression = 127;
        volumeStale = expressionStale = snap = false;
        gain.setCurrentAndTargetValue (target());
        return;
    }
    else
    {
        return;
    }

    gain.setTargetValue (target());
}

void PlayedLevel::apply (const te::PluginRenderContext& fc) noexcept
{
    if (! on || fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;

    auto& buffer = *fc.destBuffer;
    const auto channels = juce::jmin (2, buffer.getNumChannels());
    int done = 0;

    const auto upTo = [&] (int end)
    {
        if (gain.isSmoothing() || ! juce::exactlyEqual (gain.getTargetValue(), 1.0f))
            for (int i = done; i < end; ++i)
            {
                const auto g = gain.getNextValue();
                for (int ch = 0; ch < channels; ++ch)
                    buffer.getWritePointer (ch, fc.bufferStartSample)[i] *= g;
            }
        done = end;
    };

    if (fc.bufferForMidiMessages != nullptr)
    {
        if (fc.bufferForMidiMessages->isAllNotesOff)
            volumeStale = expressionStale = snap = true;

        for (const auto& m : *fc.bufferForMidiMessages)
        {
            upTo (juce::jlimit (done, fc.bufferNumSamples, juce::roundToInt (m.getTimeStamp() * rate)));
            hear (m);
        }
    }

    upTo (fc.bufferNumSamples);
}

void SynthInstrument::initialise (const te::PluginInitialisationInfo& info)
{
    te::FourOscPlugin::initialise (info);
    played.prepare (info.sampleRate, edit, PlayedLevel::Hears::both);
}

void SynthInstrument::applyToBuffer (const te::PluginRenderContext& fc)
{
    te::FourOscPlugin::applyToBuffer (fc);
    played.apply (fc);
}

} // namespace label
