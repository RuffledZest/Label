#include "dsp/DrumSampler.h"
#include "dsp/DrumSounds.h"

#include <atomic>
#include <cmath>
#include <thread>

namespace label
{

namespace
{
    constexpr float quietestDb = -60.0f; // and silent there
}

const char* DrumSampler::xmlTypeName = "labelDrums";
const juce::Identifier DrumSampler::padsProperty ("pads");
const juce::Identifier DrumSampler::kitProperty ("kit");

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

void DrumSampler::setKit (const juce::String& id, juce::UndoManager* um)
{
    if (id.isEmpty())
        state.removeProperty (kitProperty, um);
    else
        state.setProperty (kitProperty, id, um);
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

    if (tree == state && (property == padsProperty || property == kitProperty))
        triggerAsyncUpdate(); // once for several changes in a row (a drag)
}

double DrumSampler::ringSeconds (int note) const
{
    const auto index = note - drums::firstNote;
    return juce::isPositiveAndBelow (index, drums::numPads) ? rings[(size_t) index] * tuneStretch() : 0.0;
}

void DrumSampler::offer (const juce::String& file, std::shared_ptr<const drums::Sample> sample, double rate)
{
    if (rate == kitRate && sample != nullptr)
        files[file] = std::move (sample);
}

/** Reads the pads' files that aren't read yet into `files`, several at a time (each once, however
    many pads use it): a kit of long sounds at another rate takes a while. */
void DrumSampler::readFiles (const drums::Pads& settings, double newRate)
{
    struct Job
    {
        juce::String key;
        juce::File file;
        double start, end;
        std::shared_ptr<const drums::Sample> sample;
    };

    std::vector<Job> jobs;
    for (const auto& pad : settings)
        if (const auto key = drums::soundKey (pad); pad.file.isNotEmpty() && files.count (key) == 0
            && std::none_of (jobs.begin(), jobs.end(), [&] (const Job& j) { return j.key == key; }))
            // A private copy: two threads mustn't share a File's text (JUCE converts it in place).
            jobs.push_back ({ key, juce::File (juce::String::fromUTF8 (drums::fileOf (pad, bundle()).getFullPathName().toRawUTF8())), pad.start, pad.end, nullptr });

    auto& formats = engine.getAudioFileFormatManager().readFormatManager;
    std::atomic<size_t> next { 0 };
    const auto work = [&]
    {
        for (size_t i; (i = next++) < jobs.size();)
            jobs[i].sample = drums::readSample (formats, jobs[i].file, newRate, jobs[i].start, jobs[i].end);
    };

    std::vector<std::thread> helpers;
    for (size_t i = 1; i < juce::jmin (jobs.size(), (size_t) 4); ++i)
        helpers.emplace_back (work);
    work();
    for (auto& helper : helpers)
        helper.join();

    for (auto& job : jobs)
        if (job.sample != nullptr)
            files[job.key] = std::move (job.sample);
}

void DrumSampler::makeKit (double newRate)
{
    cancelPendingUpdate();

    if (kitRate != newRate)
        files.clear();

    auto kit = std::make_unique<drums::Kit>();
    std::map<juce::String, std::shared_ptr<const drums::Sample>> used;
    const auto settingsOfAll = pads();
    const auto kitId = this->kit();
    readFiles (settingsOfAll, newRate);
    rings.fill (0.0);

    for (const auto& settings : settingsOfAll)
    {
        drums::Pad pad;
        pad.note = settings.note;
        pad.gain = juce::Decibels::decibelsToGain (settings.gainDb);
        pad.pan = settings.pan;
        pad.semitones = settings.tune;
        pad.decaySeconds = settings.decay;
        pad.choke = settings.choke;
        pad.oneShot = ! settings.held;

        // The kit's own sound, or the file. A missing file's pad is silent, and looked for again at
        // the next change.
        const auto own = drums::soundOn (kitId, settings.note);
        const auto key = settings.file.isEmpty() ? "kit " + own : drums::soundKey (settings);
        if (const auto found = files.find (key); found != files.end())
            pad.sample = found->second;
        else if (settings.file.isEmpty())
            pad.sample = drums::atRate (drums::makeSound (own), drums::soundRate, newRate);

        if (pad.sample != nullptr)
        {
            used[key] = pad.sample;
            auto ring = settings.held ? 0.0 : pad.sample->length() / newRate / std::exp2 (settings.tune / 12.0);
            if (settings.decay > 0)
                ring = juce::jmin (ring, (double) settings.decay);
            rings[(size_t) (settings.note - drums::firstNote)] = ring;
        }

        kit->pads.push_back (std::move (pad));
    }

    files = std::move (used);
    kitRate = newRate;
    player.setKit (std::move (kit));
}

void DrumSampler::initialise (const te::PluginInitialisationInfo& info)
{
    if (kitRate != info.sampleRate || isUpdatePending())
        makeKit (info.sampleRate);

    player.prepare (info.sampleRate);
    played.prepare (info.sampleRate, edit, PlayedLevel::Hears::both);
    gain.reset (info.sampleRate, 0.02);
    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (level->getCurrentValue(), quietestDb));
}

void DrumSampler::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, levelValue, tuneValue);

    for (const auto& property : { padsProperty, kitProperty })
        if (v.hasProperty (property))
            state.setProperty (property, v[property], getUndoManager());
        else
            state.removeProperty (property, getUndoManager());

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

    played.apply (fc);
}

} // namespace label
