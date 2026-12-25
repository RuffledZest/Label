#include "daw/Harmony.h"
#include "daw/Instruments.h"
#include "daw/MidiTakes.h"
#include "daw/SongKey.h"
#include "daw/TrackCopy.h"
#include "daw/Vocals.h"
#include "dsp/DrumSampler.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace label::harmony
{

namespace music = ai::music;

namespace
{
    constexpr double timingSeconds = 0.015;
    constexpr float wanderCents = 8.0f;

    /** Notes this close (beats) are sung in one breath: they stay joined. */
    constexpr double joined = 0.02;

    std::vector<te::MidiClip*> midiClipsOf (te::AudioTrack& track)
    {
        std::vector<te::MidiClip*> clips;
        for (auto* clip : track.getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                clips.push_back (midi);
        return clips;
    }

    bool playsDrums (te::AudioTrack& track)
    {
        return std::any_of (track.pluginList.begin(), track.pluginList.end(), [] (auto* p) { return dynamic_cast<DrumSampler*> (p) != nullptr; });
    }

    /** How far a part `steps` away usually is, in semitones: a third is 3 or 4. */
    double usualDistance (int steps)    { return steps * 12.0 / 7.0; }
}

const std::vector<Part>& parts()
{
    static const std::vector<Part> all {
        { "thirdAbove",  "Third Above",  2,  0.35f },
        { "thirdBelow",  "Third Below",  -2, -0.35f },
        { "fifthAbove",  "Fifth Above",  4,  0.5f },
        { "sixthBelow",  "Sixth Below",  -5, -0.5f },
        { "octaveAbove", "Octave Above", 7,  0.2f },
        { "octaveBelow", "Octave Below", -7, -0.2f },
        { "double",      "Double",       0,  0.5f },
    };
    return all;
}

const Part* partNamed (const juce::String& id)
{
    for (const auto& part : parts())
        if (id == part.id)
            return &part;
    return nullptr;
}

bool needsKey (const Part& part)    { return part.steps % 7 != 0; }

std::optional<SongKey> keyFor (te::Edit& edit)
{
    if (const auto own = songkey::keyOf (edit))
    {
        music::Key key;
        key.tonic = own->root;
        key.minor = own->scale.containsIgnoreCase ("minor");
        if (own->scale == "Harmonic minor")
            key.kind = "harmonic minor";
        return SongKey { key, false };
    }

    std::vector<music::Note> notes;
    for (auto* track : te::getAudioTracks (edit))
        if (! playsDrums (*track))
            for (auto* clip : midiClipsOf (*track))
                if (! clip->isMuted())
                    for (auto* note : clip->getSequence().getNotes())
                        notes.push_back ({ note->getNoteNumber(), note->getStartBeat().inBeats(), note->getLengthBeats().inBeats(), note->getVelocity() });
    if (notes.empty())
        return {};
    return SongKey { music::detectKey (notes), true };
}

int noteFor (int pitch, int steps, const music::Key& key)
{
    auto moved = pitch + steps / 7 * 12;
    if (steps % 7 != 0)
    {
        // From the key's note at or under this one, and from the one at or over it.
        auto low = pitch, high = pitch;
        while (! key.contains (low)) --low;
        while (! key.contains (high)) ++high;
        const auto fromLow = music::moveByScaleSteps (low, steps, key), fromHigh = music::moveByScaleSteps (high, steps, key);
        const auto off = [&] (int to) { return std::abs (to - pitch - usualDistance (steps)); };
        moved = off (fromHigh) < off (fromLow) ? fromHigh : fromLow;
    }
    while (moved > 127) moved -= 12;
    while (moved < 0) moved += 12;
    return moved;
}

void loosen (te::AudioTrack& track, int seed)
{
    auto& edit = track.edit;
    auto* um = &edit.getUndoManager();
    juce::Random random (seed);
    const auto either = [&random] { return random.nextDouble() * 2.0 - 1.0; };

    for (auto* clip : midiClipsOf (track))
    {
        // A copy of the list: moving a note sorts it again.
        const auto notes = juce::Array<te::MidiNote*> (clip->getSequence().getNotes());
        if (notes.isEmpty())
            continue;

        struct Times { double start, end; };
        std::vector<Times> moved;
        for (auto* note : notes)
        {
            const auto at = note->getEditStartTime (*clip);
            const auto shift = either() * timingSeconds * edit.tempoSequence.getBeatsPerSecondAt (at);
            moved.push_back ({ juce::jmax (0.0, note->getStartBeat().inBeats() + shift), note->getEndBeat().inBeats() + shift });
        }
        for (int i = 0; i + 1 < notes.size(); ++i)
            if (std::abs (notes[i + 1]->getStartBeat().inBeats() - notes[i]->getEndBeat().inBeats()) < joined)
                moved[(size_t) i].end = moved[(size_t) i + 1].start;

        const auto first = notes.getFirst()->getStartBeat().inBeats(), last = notes.getLast()->getEndBeat().inBeats();
        for (int i = 0; i < notes.size(); ++i)
            notes[i]->setStartAndLength (tracktion::BeatPosition::fromBeats (moved[(size_t) i].start),
                                         tracktion::BeatDuration::fromBeats (juce::jmax (0.05, moved[(size_t) i].end - moved[(size_t) i].start)), um);

        // The wander goes on top of the pitch that was drawn. A curve is 0 outside its points, so
        // its ends get a point just outside them, or the wander would slope into them.
        const auto drawn = vocals::curveOf (*clip, vocal::Param::pitch);
        vocal::Curve curve;
        std::set<double> beats;
        for (const auto& [beat, cents] : drawn)
        {
            curve.points.emplace_back (beat, cents);
            beats.insert (beat);
        }
        if (! drawn.empty())
        {
            beats.insert (drawn.front().first - 0.001);
            beats.insert (drawn.back().first + 0.001);
        }
        std::vector<std::pair<double, float>> wander;
        for (auto beat = juce::jmax (0.0, first - 1.0); beat < last + 1.0; beat += 1.0)
        {
            wander.emplace_back (beat, wanderCents * (float) either());
            beats.insert (beat);
        }
        vocal::Curve drift;
        drift.points = { wander.begin(), wander.end() };

        vocals::BeatCurve sung;
        for (const auto beat : beats)
            if (beat >= 0)
                sung.emplace_back (beat, curve.valueAt (beat) + drift.valueAt (beat));
        vocals::setCurve (*clip, vocal::Param::pitch, sung, um);
    }
}

te::AudioTrack* add (te::AudioTrack& lead, const Part& part, const music::Key& key, juce::String& error)
{
    auto& edit = lead.edit;
    auto* um = &edit.getUndoManager();
    auto* track = trackcopy::duplicate (lead, error);
    if (track == nullptr)
        return nullptr;

    const auto wanted = lead.getName() + " " + part.name;
    const auto tracks = te::getAudioTracks (edit);
    const auto taken = std::any_of (tracks.begin(), tracks.end(), [&] (auto* t) { return t != track && t->getName() == wanted; });
    track->setName (taken ? trackcopy::nextName (edit, wanted) : wanted);

    for (auto* clip : midiClipsOf (*track))
    {
        // The take that plays is the one that's harmonised.
        if (const auto takes = miditakes::contentsOf (*clip); takes.size() > 1)
            miditakes::setTakes (*clip, { takes[miditakes::current (*clip)] }, 0, um);

        const auto notes = juce::Array<te::MidiNote*> (clip->getSequence().getNotes());
        for (auto* note : notes)
            note->setNoteNumber (noteFor (note->getNoteNumber(), part.steps, key), um);
    }

    if (part.steps == 0)
        loosen (*track, juce::String (track->getName()).hashCode());

    if (auto* volume = track->getVolumePlugin())
    {
        volume->setVolumeDb (volume->getVolumeDb() + levelDb);
        volume->setPan (part.pan);
    }
    return track;
}

} // namespace label::harmony
