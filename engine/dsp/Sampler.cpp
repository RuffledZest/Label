#include "dsp/Sampler.h"
#include "dsp/DrumPads.h"
#include "dsp/DrumSampler.h"

#include <cmath>

namespace label
{

namespace sampler
{

bool Settings::operator== (const Settings& o) const
{
    return name == o.name && file == o.file && length == o.length && root == o.root && start == o.start && end == o.end && loop == o.loop
        && loopStart == o.loopStart && loopEnd == o.loopEnd && oneShot == o.oneShot;
}

Settings settingsFrom (const juce::String& property)
{
    Settings s;
    const auto json = juce::JSON::parse (property);
    auto* o = json.getDynamicObject();
    if (o == nullptr)
        return s;

    const auto seconds = [o] (const char* key)
    {
        const auto v = o->getProperty (key);
        const auto n = v.isDouble() || v.isInt() || v.isInt64() ? (double) v : 0.0;
        return std::isfinite (n) ? juce::jlimit (0.0, drums::longestSeconds, n) : 0.0;
    };

    s.name = o->getProperty ("name").toString().substring (0, 60);
    s.file = o->getProperty ("file").toString();
    if (const auto root = o->getProperty ("root"); root.isInt() || root.isDouble() || root.isInt64())
        s.root = juce::jlimit (0, 127, (int) root);
    s.length = seconds ("length");
    s.start = seconds ("start");
    s.end = seconds ("end");
    s.loop = (bool) o->getProperty ("loop");
    s.loopStart = seconds ("loopStart");
    s.loopEnd = seconds ("loopEnd");
    s.oneShot = (bool) o->getProperty ("oneShot");
    return s;
}

juce::String toProperty (const Settings& s)
{
    const Settings standard;
    if (s == standard)
        return {};

    auto* o = new juce::DynamicObject();
    const juce::var object (o);
    if (s.name.isNotEmpty())    o->setProperty ("name", s.name);
    if (s.file.isNotEmpty())    o->setProperty ("file", s.file);
    if (s.length > 0)           o->setProperty ("length", s.length);
    if (s.root != standard.root) o->setProperty ("root", s.root);
    if (s.start > 0)            o->setProperty ("start", s.start);
    if (s.end > 0)              o->setProperty ("end", s.end);
    if (s.loop)                 o->setProperty ("loop", true);
    if (s.loopStart > 0)        o->setProperty ("loopStart", s.loopStart);
    if (s.loopEnd > 0)          o->setProperty ("loopEnd", s.loopEnd);
    if (s.oneShot)              o->setProperty ("oneShot", true);
    return juce::JSON::toString (object, true);
}

Settings inOrder (Settings s)
{
    constexpr double shortest = 0.005;
    const auto length = s.length > 0 ? s.length : drums::longestSeconds;
    const auto tidy = [] (double& from, double& to, double lowest, double highest)
    {
        from = juce::jlimit (lowest, juce::jmax (lowest, highest - shortest), from);
        if (to > 0)
            to = juce::jlimit (juce::jmin (highest, from + shortest), highest, to);
        if (to >= highest)
            to = 0; // as far as it goes
    };

    tidy (s.start, s.end, 0, length);

    if (s.loop && ! s.oneShot)
    {
        const auto end = s.end > 0 ? s.end : length;
        if (s.loopStart >= end || (s.loopEnd > 0 && s.loopEnd <= s.start))
            s.loopStart = s.loopEnd = 0; // the part was moved off it while it was off: all of the part
        if (s.loopStart > 0 || s.loopEnd > 0)
            tidy (s.loopStart, s.loopEnd, s.start, end);
    }
    else
        tidy (s.loopStart, s.loopEnd, 0, length); // not in use: kept for when it is

    return s;
}

juce::File fileOf (const Settings& s, const juce::File& bundle)
{
    if (s.file.isEmpty())
        return {};

    return juce::File::isAbsolutePath (s.file) ? juce::File (s.file) : bundle.getChildFile (s.file);
}

Settings settingsFor (juce::AudioFormatManager& formats, const juce::File& file)
{
    Settings s;
    s.name = file.getFileNameWithoutExtension().substring (0, 60);

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || ! (reader->sampleRate > 0))
        return s;

    const auto& data = reader->metadataValues;
    const auto length = juce::jmin (drums::longestSeconds, (double) reader->lengthInSamples / reader->sampleRate);
    s.length = length;

    if (data.containsKey ("MidiUnityNote"))
        if (const auto note = data["MidiUnityNote"].getIntValue(); note > 0 && note < 128)
            s.root = note;

    // An AIFF always claims two loops, and names their markers instead of their positions.
    if (data["NumSampleLoops"].getIntValue() > 0 && data.containsKey ("Loop0Start") && data.containsKey ("Loop0End"))
    {
        const auto from = data["Loop0Start"].getLargeIntValue() / reader->sampleRate;
        const auto to = (data["Loop0End"].getLargeIntValue() + 1) / reader->sampleRate; // the last frame played

        if (from >= 0 && to > from && to <= length + 0.001)
        {
            s.loop = true;
            s.loopStart = from;
            s.loopEnd = to;
        }
    }

    return inOrder (s);
}

} // namespace sampler

namespace
{
    constexpr float quietestDb = -60.0f; // and silent there
}

const char* Sampler::xmlTypeName = "labelSampler";
const juce::Identifier Sampler::soundProperty ("sound");

te::AutomatableParameter::Ptr Sampler::add (te::AutomatableParameter::Ptr& target, const char* id, const juce::String& name,
                                            juce::NormalisableRange<float> range, float initial, const char* unit)
{
    auto value = std::make_unique<juce::CachedValue<float>>();
    value->referTo (state, id, getUndoManager(), initial);

    const juce::String u (unit);
    target = addParam (id, name, range,
                       [u] (float v)
                       {
                           if (u == "s")
                               return v < 1.0f ? juce::String (juce::roundToInt (v * 1000.0f)) + " ms" : juce::String (v, 2) + " s";
                           if (u == "dB" && v <= quietestDb)
                               return juce::String ("-inf dB");
                           if (u == "%")
                               return juce::String (juce::roundToInt (v)) + " %";
                           return (u == "st" && v > 0.0f ? "+" : "") + juce::String (v, 1) + " " + u;
                       },
                       [u] (const juce::String& s) { return s.getFloatValue() * (u == "s" && s.contains ("ms") ? 0.001f : 1.0f); });
    target->attachToCurrentValue (*value);
    values.emplace_back (&target, std::move (value));
    return target;
}

Sampler::Sampler (te::PluginCreationInfo info) : te::Plugin (info)
{
    // Times rise slowly at first: a slider's left half is where the short ones are.
    const auto time = [] (float longest) { juce::NormalisableRange<float> r (0.0f, longest); r.setSkewForCentre (longest * 0.08f); return r; };

    add (level, "level", TRANS ("Level"), { quietestDb, 12.0f }, 0.0f, "dB");
    add (tune, "tune", TRANS ("Tune"), { -24.0f, 24.0f }, 0.0f, "st");
    add (attack, "attack", TRANS ("Attack"), time (5.0f), 0.0f, "s");
    add (decay, "decay", TRANS ("Decay"), time (10.0f), 1.0f, "s");
    add (sustain, "sustain", TRANS ("Sustain"), { 0.0f, 100.0f }, 100.0f, "%");
    add (release, "release", TRANS ("Release"), time (10.0f), 0.1f, "s");
}

Sampler::~Sampler()
{
    notifyListenersOfDeletion();
    cancelPendingUpdate();
    for (auto& [param, value] : values)
        (*param)->detachFromCurrentValue();
}

juce::File Sampler::bundle() const
{
    return DrumSampler::bundleOf (edit);
}

void Sampler::setSound (const sampler::Settings& s, juce::UndoManager* um)
{
    if (const auto text = sampler::toProperty (s); text.isEmpty())
        state.removeProperty (soundProperty, um);
    else
        state.setProperty (soundProperty, text, um);
}

bool Sampler::fileMissing() const
{
    const auto s = sound();
    return s.file.isNotEmpty() && ! sampler::fileOf (s, bundle()).existsAsFile();
}

double Sampler::ringSeconds (int note, double held) const
{
    const auto s = sound();
    const auto played = juce::jmax (0.0, (s.end > 0 ? s.end : s.length) - s.start);
    const auto whole = played * std::exp2 ((s.root - note - (double) tune->getCurrentValue()) / 12.0);
    if (s.oneShot)
        return whole;

    const auto letGo = held + (double) release->getCurrentValue();
    return s.loop ? letGo : juce::jmin (letGo, whole);
}

double Sampler::getTailLength() const
{
    // One-shot: as long as its lowest usual note, two octaves down, may ring.
    return juce::jmax ((double) release->getCurrentValue(), ringSeconds (sound().root - 24));
}

void Sampler::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    te::Plugin::valueTreePropertyChanged (tree, property);

    // While it is off, Tracktion doesn't run it: notes would freeze and go on where they stopped
    // when it is turned on again.
    if (tree == state && property == te::IDs::enabled)
        player.clear();

    if (tree == state && property == soundProperty)
        triggerAsyncUpdate(); // once for several changes in a row (a drag)
}

void Sampler::offer (const juce::String& file, std::shared_ptr<const drums::Sample> sample, double rate)
{
    if (sample != nullptr && rate == madeFor)
    {
        cachedFile = file;
        cached = std::move (sample);
    }
}

void Sampler::makeSound (double newRate)
{
    cancelPendingUpdate();
    const auto s = sound();

    // A missing file is looked for again at the next change.
    if (madeFor != newRate || cachedFile != s.file || cached == nullptr)
    {
        cachedFile = s.file;
        cached = s.file.isEmpty() ? nullptr
                                  : drums::readSample (engine.getAudioFileFormatManager().readFormatManager, sampler::fileOf (s, bundle()), newRate);
    }

    madeFor = newRate;
    const auto length = cached != nullptr ? cached->length() : 0;
    const auto frame = [newRate] (double seconds) { return juce::roundToInt (seconds * newRate); };
    const auto end = s.end > 0 ? juce::jmin (length, frame (s.end)) : length;
    const auto loopEnd = s.loopEnd > 0 ? juce::jmin (end, frame (s.loopEnd)) : end;

    auto made = sampler::prepared (cached, s.root, frame (s.start), end, s.loop ? frame (s.loopStart) : 0, s.loop ? loopEnd : 0, s.oneShot, newRate);
    player.setSound (std::move (made));
}

void Sampler::initialise (const te::PluginInitialisationInfo& info)
{
    if (madeFor != info.sampleRate || isUpdatePending())
        makeSound (info.sampleRate);

    player.prepare (info.sampleRate);
    played.prepare (info.sampleRate, edit, PlayedLevel::Hears::both);
    gain.reset (info.sampleRate, 0.02);
    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (level->getCurrentValue(), quietestDb));
}

void Sampler::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    for (auto& [param, value] : values)
        te::copyPropertiesToCachedValues (v, *value);

    if (v.hasProperty (soundProperty))
        state.setProperty (soundProperty, v[soundProperty], getUndoManager());
    else
        state.removeProperty (soundProperty, getUndoManager());

    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void Sampler::handle (const juce::MidiMessage& m) noexcept
{
    if (m.isNoteOn())
        player.noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())
        player.noteOff (m.getNoteNumber());
    else if (m.isSustainPedalOn())
        player.pedal (true);
    else if (m.isSustainPedalOff())
        player.pedal (false);
    else if (m.isPitchWheel())
        player.bend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f);
    else if (m.isAllSoundOff())
        player.fadeAll();
    else if (m.isAllNotesOff())
        player.releaseAll();
}

void Sampler::applyToBuffer (const te::PluginRenderContext& fc)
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
    player.beginBlock ({ attack->getCurrentValue(), decay->getCurrentValue(), sustain->getCurrentValue() / 100.0f,
                         release->getCurrentValue(), tune->getCurrentValue() });
    int done = 0;

    if (fc.bufferForMidiMessages != nullptr)
    {
        // Playback jumped or stopped: the notes from before it end. Where the pitch wheel is at the
        // new place comes with the messages below.
        if (fc.bufferForMidiMessages->isAllNotesOff)
            player.jumped();

        // Render up to each message, then let it act: a note starts on its own frame.
        for (const auto& m : *fc.bufferForMidiMessages)
        {
            const auto at = juce::jlimit (done, count - 1, juce::roundToInt (m.getTimeStamp() * madeFor));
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
