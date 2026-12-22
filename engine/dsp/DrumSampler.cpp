#include "dsp/DrumSampler.h"
#include "dsp/DrumSounds.h"

namespace label
{

namespace
{
    constexpr float quietestDb = -60.0f; // and silent there

    /** `from` as it plays at `rate`. */
    std::shared_ptr<const drums::Sample> atRate (std::shared_ptr<const drums::Sample> from, double fromRate, double rate)
    {
        if (from == nullptr || std::abs (fromRate - rate) < 0.01)
            return from;

        auto to = std::make_shared<drums::Sample>();
        const auto ratio = fromRate / rate;
        const auto length = (int) std::ceil (from->length() / ratio);

        for (auto [in, out] : { std::pair (&from->left, &to->left), std::pair (&from->right, &to->right) })
        {
            // The interpolator's output comes `lag` input frames late: that much silence is fed
            // after the end, and that much output dropped at the start, so hits stay on the beat.
            juce::Interpolators::WindowedSinc interpolator;
            const auto lag = (int) std::round (juce::Interpolators::WindowedSinc::getBaseLatency() / ratio);
            auto padded = *in;
            padded.resize (in->size() + 512, 0.0f);
            std::vector<float> all ((size_t) (length + lag));
            interpolator.process (ratio, padded.data(), all.data(), length + lag, (int) padded.size(), 0);
            out->assign (all.begin() + lag, all.end());
        }

        return to;
    }
}

const char* DrumSampler::xmlTypeName = "labelDrums";

DrumSampler::DrumSampler (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto* um = getUndoManager();
    levelValue.referTo (state, "level", um, 0.0f);
    tuneValue.referTo (state, "tune", um, 0.0f);

    level = addParam ("level", TRANS ("Level"), { quietestDb, 12.0f },
                      [] (float v) { return v <= quietestDb ? juce::String ("-inf dB") : juce::String (v, 1) + " dB"; },
                      [] (const juce::String& s) { return s.getFloatValue(); });
    tune = addParam ("tune", TRANS ("Tune"), { -12.0f, 12.0f },
                     [] (float v) { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " st"; },
                     [] (const juce::String& s) { return s.getFloatValue(); });
    level->attachToCurrentValue (levelValue);
    tune->attachToCurrentValue (tuneValue);
}

DrumSampler::~DrumSampler()
{
    notifyListenersOfDeletion();
    level->detachFromCurrentValue();
    tune->detachFromCurrentValue();
}

bool DrumSampler::hasNameForMidiNoteNumber (int note, int, juce::String& name)
{
    for (const auto& s : drums::sounds())
        if (s.note == note)
        {
            name = s.name;
            return true;
        }

    return false;
}

void DrumSampler::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    te::Plugin::valueTreePropertyChanged (tree, property);

    // While it is off, Tracktion doesn't run it: hits would freeze and go on where they stopped
    // when it is turned on again.
    if (tree == state && property == te::IDs::enabled)
        player.clear();
}

void DrumSampler::makeKit (double newRate)
{
    auto kit = std::make_unique<drums::Kit>();
    int longest = 0;

    for (const auto& s : drums::sounds())
    {
        drums::Pad pad;
        pad.note = s.note;
        pad.choke = s.choke;
        pad.sample = atRate (drums::makeSound (s.id), drums::soundRate, newRate);
        longest = juce::jmax (longest, pad.sample->length());
        kit->pads.push_back (std::move (pad));
    }

    tailSeconds = longest / newRate;
    kitRate = newRate;
    player.setKit (std::move (kit));
}

void DrumSampler::initialise (const te::PluginInitialisationInfo& info)
{
    if (kitRate != info.sampleRate)
        makeKit (info.sampleRate);

    player.prepare (info.sampleRate);
    gain.reset (info.sampleRate, 0.02);
    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (level->getCurrentValue(), quietestDb));
}

void DrumSampler::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, levelValue, tuneValue);

    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void DrumSampler::handle (const juce::MidiMessage& m) noexcept
{
    if (m.isNoteOn())
        player.noteOn (m.getNoteNumber(), m.getFloatVelocity(), tune->getCurrentValue());
    else if (m.isNoteOff())
        player.noteOff (m.getNoteNumber());
    else if (m.isAllSoundOff())
        player.fadeAll();
    else if (m.isAllNotesOff())
        player.releaseAll();
}

void DrumSampler::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0)
        return;

    auto& buffer = *fc.destBuffer;
    const auto start = fc.bufferStartSample, count = fc.bufferNumSamples;
    buffer.clear (start, count); // an instrument's sound replaces what came in

    if (buffer.getNumChannels() < 2)
        return;

    auto* left = buffer.getWritePointer (0, start);
    auto* right = buffer.getWritePointer (1, start);
    player.beginBlock();
    int done = 0;

    if (fc.bufferForMidiMessages != nullptr)
    {
        // Playback jumped or stopped: the hits from before it end.
        if (fc.bufferForMidiMessages->isAllNotesOff)
            player.fadeAll();

        // Render up to each message, then let it act: a hit starts on its own frame.
        for (const auto& m : *fc.bufferForMidiMessages)
        {
            const auto at = juce::jlimit (done, count - 1, juce::roundToInt (m.getTimeStamp() * kitRate));
            player.render (left + done, right + done, at - done);
            done = at;
            handle (m);
        }
    }

    player.render (left + done, right + done, count - done);
    player.endBlock();

    gain.setTargetValue (juce::Decibels::decibelsToGain (level->getCurrentValue(), quietestDb));
    for (int i = 0; i < count; ++i)
    {
        const auto g = gain.getNextValue();
        left[i] *= g;
        right[i] *= g;
    }
}

} // namespace label
