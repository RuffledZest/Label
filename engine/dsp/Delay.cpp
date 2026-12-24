#include "dsp/Delay.h"

#include <cmath>

namespace label
{

namespace
{
    juce::String share (float v)    { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
    juce::String ms (float v)       { return juce::String (v, v < 10.0f ? 1 : 0) + " ms"; }
    juce::String hz (float v)       { return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0f, 1) + " kHz"; }
    juce::String onOff (float v)    { return v >= 0.5f ? "On" : "Off"; }

    juce::String noteName (float v)
    {
        return DelayEffect::notes()[(size_t) juce::jlimit (0, (int) DelayEffect::notes().size() - 1, juce::roundToInt (v))].name;
    }

    /** How far a one-pole filter at this frequency moves towards its input each sample. */
    float stepFor (float frequency, double rate)
    {
        return (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * frequency / rate));
    }

    constexpr float lowestCut = 20.0f, highestCut = 20000.0f;
}

const char* DelayEffect::xmlTypeName = "labelDelay";

const std::array<DelayEffect::Note, 13>& DelayEffect::notes()
{
    static const std::array<Note, 13> list { {
        { 0.125, "1/32" }, { 1.0 / 6.0, "1/16 triplet" }, { 0.25, "1/16" }, { 1.0 / 3.0, "1/8 triplet" }, { 0.375, "1/16 dotted" },
        { 0.5, "1/8" }, { 2.0 / 3.0, "1/4 triplet" }, { 0.75, "1/8 dotted" }, { 1.0, "1/4" }, { 1.5, "1/4 dotted" },
        { 2.0, "1/2" }, { 3.0, "1/2 dotted" }, { 4.0, "1/1" } } };
    return list;
}

double DelayEffect::noteSeconds (int n, double tempo)
{
    auto seconds = notes()[(size_t) juce::jlimit (0, (int) notes().size() - 1, n)].quarters * 60.0 / juce::jmax (1.0, tempo);
    while (seconds > longest)
        seconds *= 0.5;
    return seconds;
}

DelayEffect::DelayEffect (te::PluginCreationInfo info)
    : ModulationPlugin (info, {
          { "sync", "Sync", { 0.0f, 1.0f, 1.0f }, 1.0f, onOff },
          { "note", "Note", { 0.0f, (float) notes().size() - 1.0f, 1.0f }, 7.0f, noteName },
          { "time", "Time", { 1.0f, 2000.0f, 0.0f, 0.4f }, 350.0f, ms },
          { "feedback", "Feedback", { 0.0f, 0.95f }, 0.4f, share },
          { "lowCut", "Low cut", { lowestCut, 2000.0f, 0.0f, 0.3f }, 150.0f, hz },
          { "highCut", "High cut", { 500.0f, highestCut, 0.0f, 0.3f }, 6000.0f, hz },
          { "pingPong", "Ping-pong", { 0.0f, 1.0f, 1.0f }, 0.0f, onOff },
          { "mix", "Mix", { 0.0f, 1.0f }, 0.25f, share },
      })
{
}

DelayEffect::~DelayEffect()
{
    notifyListenersOfDeletion();
}

void DelayEffect::initialise (const te::PluginInitialisationInfo& info)
{
    position = std::make_unique<tracktion::tempo::Sequence::Position> (te::createPosition (edit.tempoSequence));
    position->set (info.startTime);
    bpm = position->getTempo();
    ModulationPlugin::initialise (info);
}

void DelayEffect::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (position != nullptr)
    {
        position->set (fc.editTime.getStart());
        bpm = position->getTempo();
    }

    ModulationPlugin::applyToBuffer (fc);
}

void DelayEffect::prepareProcessor (const juce::dsp::ProcessSpec& spec)
{
    sampleRate = spec.sampleRate;
    memory.setSize (maxChannels, (int) std::ceil (longest * sampleRate) + 4);
    fadeLength = juce::jmax (1, juce::roundToInt (0.03 * sampleRate));
    wet.reset (sampleRate, 0.02);
    turn.reset (sampleRate, 0.02);
}

double DelayEffect::wantedSamples() const
{
    const auto seconds = valueOf (sync) >= 0.5f ? noteSeconds (juce::roundToInt (valueOf (note)), bpm) : valueOf (time) / 1000.0;
    return juce::jlimit (1.0, (double) memory.getNumSamples() - 3.0, seconds * sampleRate);
}

void DelayEffect::applyParameters()
{
    wet.setTargetValue (valueOf (mix));
    turn.setTargetValue (valueOf (feedback));
    // At the end of its range a cut is off.
    lowStep = valueOf (lowCut) <= lowestCut ? 0.0f : stepFor (valueOf (lowCut), sampleRate);
    highStep = valueOf (highCut) >= highestCut ? 1.0f : stepFor (valueOf (highCut), sampleRate);

    if (const auto wanted = wantedSamples(); fadeLeft == 0 && std::abs (wanted - now) > 0.01)
    {
        next = wanted;
        fadeLeft = fadeLength;
    }
}

void DelayEffect::resetProcessor()
{
    memory.clear();
    writeAt = 0;
    now = next = wantedSamples();
    fadeLeft = 0;
    low.fill (0.0f);
    high.fill (0.0f);
    wet.setCurrentAndTargetValue (valueOf (mix));
    turn.setCurrentAndTargetValue (valueOf (feedback));
}

float DelayEffect::read (int channel, double delay) const
{
    const auto size = memory.getNumSamples();
    auto at = writeAt - delay;
    if (at < 0.0)
        at += size;

    const auto first = juce::jmin ((int) at, size - 1);
    const auto part = (float) (at - first);
    const auto* data = memory.getReadPointer (channel);
    return data[first] + part * (data[first + 1 < size ? first + 1 : 0] - data[first]);
}

void DelayEffect::process (juce::dsp::ProcessContextReplacing<float>& context)
{
    auto& block = context.getOutputBlock();
    auto* left = block.getChannelPointer (0);
    auto* right = block.getChannelPointer (1);
    const auto bounce = valueOf (pingPong) >= 0.5f;

    for (size_t i = 0; i < block.getNumSamples(); ++i)
    {
        std::array<float, maxChannels> echo { read (0, now), read (1, now) };

        if (fadeLeft > 0)
        {
            const auto in = 1.0f - (float) fadeLeft / (float) fadeLength;
            for (int ch = 0; ch < maxChannels; ++ch)
                echo[(size_t) ch] += in * (read (ch, next) - echo[(size_t) ch]);
            if (--fadeLeft == 0)
                now = next;
        }

        for (size_t ch = 0; ch < echo.size(); ++ch)
        {
            high[ch] += highStep * (echo[ch] - high[ch]);
            JUCE_UNDENORMALISE (high[ch]);
            low[ch] += lowStep * (high[ch] - low[ch]);
            JUCE_UNDENORMALISE (low[ch]);
            echo[ch] = high[ch] - low[ch];
        }

        const auto back = turn.getNextValue(), amount = wet.getNextValue();
        const auto l = left[i], r = right[i];
        // Ping-pong: the sound goes in on the left, and each side feeds the other.
        memory.setSample (0, writeAt, bounce ? 0.5f * (l + r) + back * echo[1] : l + back * echo[0]);
        memory.setSample (1, writeAt, bounce ? back * echo[0] : r + back * echo[1]);

        // The sound keeps its level up to half way; past it, it makes room for the echoes.
        const auto dry = juce::jmin (1.0f, 2.0f - 2.0f * amount), echoes = juce::jmin (1.0f, 2.0f * amount);
        left[i] = dry * l + echoes * echo[0];
        right[i] = dry * r + echoes * echo[1];

        if (++writeAt == memory.getNumSamples())
            writeAt = 0;
    }
}

} // namespace label
