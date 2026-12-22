#include "dsp/DrumSampler.h"
#include "dsp/DrumSounds.h"

#include <cmath>

namespace label
{

namespace
{
    constexpr float quietestDb = -60.0f; // and silent there
}

const char* DrumSampler::xmlTypeName = "labelDrums";
const juce::Identifier DrumSampler::padsProperty ("pads");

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
    cancelPendingUpdate();
    level->detachFromCurrentValue();
    tune->detachFromCurrentValue();
}

juce::File DrumSampler::bundleOf (te::Edit& edit)
{
    // Label gives its edits a file in the bundle's cache (daw/Project).
    return edit.editFileRetriever != nullptr ? edit.editFileRetriever().getParentDirectory().getParentDirectory() : juce::File();
}

void DrumSampler::setPads (const drums::Pads& pads, juce::UndoManager* um)
{
    if (const auto text = drums::toProperty (pads); text.isEmpty())
        state.removeProperty (padsProperty, um);
    else
        state.setProperty (padsProperty, text, um);
}

bool DrumSampler::isMissing (const drums::PadSettings& pad) const
{
    return pad.file.isNotEmpty() && ! drums::fileOf (pad, bundle()).existsAsFile();
}

bool DrumSampler::hasNameForMidiNoteNumber (int note, int, juce::String& name)
{
    if (! juce::isPositiveAndBelow (note - drums::firstNote, drums::numPads))
        return false;

    name = pads()[(size_t) (note - drums::firstNote)].name;
    return true;
}

void DrumSampler::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    te::Plugin::valueTreePropertyChanged (tree, property);

    // While it is off, Tracktion doesn't run it: hits would freeze and go on where they stopped
    // when it is turned on again.
    if (tree == state && property == te::IDs::enabled)
        player.clear();

    if (tree == state && property == padsProperty)
        triggerAsyncUpdate(); // once for several changes in a row (a drag)
}

void DrumSampler::makeKit (double newRate)
{
    cancelPendingUpdate();

    if (kitRate != newRate)
        files.clear();

    auto kit = std::make_unique<drums::Kit>();
    std::map<juce::String, std::shared_ptr<const drums::Sample>> used;
    int longest = 0;

    for (const auto& settings : pads())
    {
        drums::Pad pad;
        pad.note = settings.note;
        pad.gain = juce::Decibels::decibelsToGain (settings.gainDb);
        pad.pan = settings.pan;
        pad.semitones = settings.tune;
        pad.decaySeconds = settings.decay;
        pad.choke = settings.choke;
        pad.oneShot = ! settings.held;

        // The standard sound, or the file (read once, however many pads and changes use it). A
        // missing file's pad is silent, and looked for again at the next change.
        const auto key = settings.file.isEmpty() ? "standard " + juce::String (settings.note) : settings.file;
        if (const auto found = files.find (key); found != files.end())
            pad.sample = found->second;
        else if (settings.file.isNotEmpty())
            pad.sample = drums::readSample (engine.getAudioFileFormatManager().readFormatManager, drums::fileOf (settings, bundle()), newRate);
        else
            for (const auto& s : drums::sounds())
                if (s.note == settings.note)
                    pad.sample = drums::atRate (drums::makeSound (s.id), drums::soundRate, newRate);

        if (pad.sample != nullptr)
        {
            used[key] = pad.sample;
            longest = juce::jmax (longest, (int) (pad.sample->length() / std::exp2 (settings.tune / 12.0)));
        }

        kit->pads.push_back (std::move (pad));
    }

    files = std::move (used);
    tailSeconds = longest / newRate;
    kitRate = newRate;
    player.setKit (std::move (kit));
}

void DrumSampler::initialise (const te::PluginInitialisationInfo& info)
{
    if (kitRate != info.sampleRate || isUpdatePending())
        makeKit (info.sampleRate);

    player.prepare (info.sampleRate);
    gain.reset (info.sampleRate, 0.02);
    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (level->getCurrentValue(), quietestDb));
}

void DrumSampler::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, levelValue, tuneValue);

    if (v.hasProperty (padsProperty))
        state.setProperty (padsProperty, v[padsProperty], getUndoManager());
    else
        state.removeProperty (padsProperty, getUndoManager());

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
