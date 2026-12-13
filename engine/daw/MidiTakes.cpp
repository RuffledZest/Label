#include "daw/MidiTakes.h"

#include "daw/Controllers.h"
#include "daw/Vocals.h"

#include <cmath>
#include <map>
#include <optional>

namespace label::miditakes
{

namespace
{
    /** The clip's takes, as JSON: { "takes": [content, ...], "take": playing }. Absent on a plain clip. */
    const juce::Identifier takesId ("labelTakes");

    double number (const juce::var& v, double fallback)
    {
        return v.isDouble() || v.isInt() || v.isInt64() ? (double) v : fallback;
    }

    bool vocalOf (const te::MidiClip& clip)
    {
        auto* track = clip.getTrack();
        return track != nullptr && vocals::isVocal (*track);
    }

    juce::var stored (const te::MidiClip& clip)
    {
        return clip.state.hasProperty (takesId) ? juce::JSON::parse (clip.state[takesId].toString()) : juce::var();
    }

    juce::var noteJson (const te::MidiNote& note, double start, double length, bool vocal)
    {
        auto* n = new juce::DynamicObject();
        n->setProperty ("pitch", note.getNoteNumber());
        n->setProperty ("start", start);
        n->setProperty ("length", length);
        n->setProperty ("velocity", note.getVelocity());

        if (vocal)
        {
            if (const auto lyric = vocals::lyricOf (note); lyric.isNotEmpty())
                n->setProperty ("lyric", lyric);

            const auto e = vocals::expressionOf (note);
            const std::pair<const char*, float> fields[] { { "vibratoDepth", e.vibratoDepth }, { "vibratoRate", e.vibratoRate },
                                                           { "vibratoDelay", e.vibratoDelay }, { "glide", e.glide } };
            for (const auto& [name, value] : fields)
                if (value >= 0)
                    n->setProperty (name, value);

            vocal::writeSoundEdits (vocals::soundEditsOf (note), *n);
        }

        return juce::var (n);
    }

    /** What the other MIDI clips on the recorded clip's track play in its stretch, in its beats;
        those clips give that stretch up. Nothing when there are none. */
    std::optional<juce::var> takeOverUnder (te::MidiClip& recorded)
    {
        auto* track = recorded.getClipTrack();
        if (track == nullptr)
            return std::nullopt;

        auto& tempo = recorded.edit.tempoSequence;
        const auto range = recorded.getPosition().time;
        const auto beatOf = [&] (tracktion::TimePosition t) { return tempo.toBeats (t).inBeats(); };
        const auto origin = beatOf (recorded.getPosition().getStartOfSource());
        const auto vocal = vocalOf (recorded);
        const auto rounded = [] (double beat) { return std::round (beat * 1.0e6) / 1.0e6; };

        juce::Array<te::MidiClip*> under;
        for (auto* clip : track->getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*> (clip); midi != nullptr && midi != &recorded)
                if (midi->getPosition().time.getIntersectionWith (range).getLength().inSeconds() > 0.001)
                    under.add (midi);

        if (under.isEmpty())
            return std::nullopt;

        juce::Array<juce::var> notes;
        std::map<juce::String, std::map<double, int>> lanes;
        std::map<juce::String, std::pair<double, int>> before; // lane -> latest before the stretch (time, value)

        for (auto* old : under)
        {
            const auto heard = old->getPosition().time.getIntersectionWith (range);
            const auto& sequence = old->getSequence();

            for (auto* note : sequence.getNotes())
            {
                const auto span = note->getEditTimeRange (*old).getIntersectionWith (heard);
                if (span.getLength().inSeconds() < 0.005)
                    continue;
                const auto start = beatOf (span.getStart()) - origin;
                notes.add (noteJson (*note, start, beatOf (span.getEnd()) - origin - start, vocal));
            }

            for (auto* e : sequence.getControllerEvents())
            {
                const auto lane = controllers::laneOf (e->getType());
                if (lane.isEmpty())
                    continue;

                const auto time = e->getEditTime (*old);
                if (time < heard.getStart())
                {
                    auto found = before.find (lane);
                    if (found == before.end() || time.inSeconds() >= found->second.first)
                        before[lane] = { time.inSeconds(), controllers::valueOf (*e) };
                }
                else if (time < heard.getEnd())
                {
                    lanes[lane][rounded (beatOf (time) - origin)] = controllers::valueOf (*e);
                }
            }
        }

        const auto startBeat = rounded (beatOf (range.getStart()) - origin);
        for (const auto& [lane, latest] : before)
            if (lanes[lane].count (startBeat) == 0)
                lanes[lane][startBeat] = latest.second;

        auto* content = new juce::DynamicObject();
        content->setProperty ("notes", notes);
        if (! lanes.empty())
        {
            auto* object = new juce::DynamicObject();
            for (const auto& [lane, events] : lanes)
            {
                juce::Array<juce::var> flat;
                for (const auto& [beat, value] : events)
                {
                    flat.add (beat);
                    flat.add (value);
                }
                object->setProperty (lane, flat);
            }
            content->setProperty ("controllers", juce::var (object));
        }

        for (auto* old : under)
            track->deleteRegionOfClip (old, range, nullptr);

        return juce::var (content);
    }
}

int count (const te::MidiClip& clip)
{
    const auto takes = stored (clip)["takes"];
    return takes.isArray() && takes.size() > 1 ? takes.size() : 1;
}

int current (const te::MidiClip& clip)
{
    return count (clip) > 1 ? juce::jlimit (0, count (clip) - 1, (int) number (stored (clip)["take"], 0)) : 0;
}

juce::var contentOf (const te::MidiList& sequence, bool vocal)
{
    juce::Array<juce::var> notes;
    for (auto* note : sequence.getNotes())
        notes.add (noteJson (*note, note->getStartBeat().inBeats(), note->getLengthBeats().inBeats(), vocal));

    auto* content = new juce::DynamicObject();
    content->setProperty ("notes", notes);
    if (const auto lanes = controllers::toJson (sequence); ! lanes.isVoid())
        content->setProperty ("controllers", lanes);
    return juce::var (content);
}

void setContent (te::MidiList& sequence, const juce::var& content, juce::UndoManager* um)
{
    sequence.removeAllNotes (um);

    if (auto* notes = content["notes"].getArray())
        for (const auto& n : *notes)
        {
            auto* note = sequence.addNote (juce::jlimit (0, 127, (int) number (n["pitch"], 60)),
                                           tracktion::BeatPosition::fromBeats (juce::jmax (0.0, number (n["start"], 0.0))),
                                           tracktion::BeatDuration::fromBeats (juce::jmax (0.001, number (n["length"], 1.0))),
                                           juce::jlimit (1, 127, (int) number (n["velocity"], 100.0)), 0, um);
            if (note == nullptr)
                continue;

            if (n["lyric"].isString())
                vocals::setLyric (*note, n["lyric"].toString(), um);

            vocals::setExpression (*note, { (float) number (n["vibratoDepth"], -1.0), (float) number (n["vibratoRate"], -1.0),
                                            (float) number (n["vibratoDelay"], -1.0), (float) number (n["glide"], -1.0) }, um);
            vocals::setSoundEdits (*note, vocal::readSoundEdits (n), um);
        }

    // Every lane Label shows goes, then the content's lanes come back.
    juce::StringArray lanes;
    for (auto* e : sequence.getControllerEvents())
        lanes.addIfNotAlreadyThere (controllers::laneOf (e->getType()));
    for (const auto& lane : lanes)
        if (lane.isNotEmpty())
            controllers::setLane (sequence, lane, juce::Array<juce::var>(), um);
    controllers::setLanes (sequence, content["controllers"], um);
}

juce::Array<juce::var> contentsOf (const te::MidiClip& clip)
{
    const auto live = contentOf (clip.getSequence(), vocalOf (clip));
    if (count (clip) < 2)
        return { live };

    juce::Array<juce::var> out (*stored (clip)["takes"].getArray());
    out.set (current (clip), live);
    return out;
}

void setTakes (te::MidiClip& clip, const juce::Array<juce::var>& given, int playing, juce::UndoManager* um)
{
    if (given.isEmpty())
        return;

    // The newest maxTakes.
    juce::Array<juce::var> contents (given);
    if (contents.size() > maxTakes)
    {
        playing -= contents.size() - maxTakes;
        contents.removeRange (0, contents.size() - maxTakes);
    }
    playing = juce::jlimit (0, contents.size() - 1, playing);

    setContent (clip.getSequence(), contents[playing], um);

    if (contents.size() < 2)
    {
        clip.state.removeProperty (takesId, um);
        return;
    }

    auto* object = new juce::DynamicObject();
    object->setProperty ("takes", contents);
    object->setProperty ("take", playing);
    clip.state.setProperty (takesId, juce::JSON::toString (juce::var (object), true), um);
}

bool select (te::MidiClip& clip, int index, juce::UndoManager* um)
{
    if (! juce::isPositiveAndBelow (index, count (clip)))
        return false;

    if (index != current (clip))
        setTakes (clip, contentsOf (clip), index, um);

    return true;
}

juce::String remove (te::MidiClip& clip, int index, juce::UndoManager* um)
{
    const auto total = count (clip);
    if (total < 2)
        return "This clip has no other takes.";
    if (! juce::isPositiveAndBelow (index, total))
        return "That take doesn't exist.";

    auto contents = contentsOf (clip);
    const auto playing = current (clip);
    contents.remove (index);
    setTakes (clip, contents, playing > index ? playing - 1 : (playing == index ? juce::jmax (0, index - 1) : playing), um);
    return {};
}

void keepOnlyPlaying (te::MidiClip& clip, juce::UndoManager* um)
{
    clip.state.removeProperty (takesId, um);
}

void fromRecording (te::MidiClip& recorded, juce::UndoManager* um)
{
    // Tracktion's passes, oldest first, as Label's takes; its own take list goes.
    juce::Array<juce::var> passes;
    const auto vocal = vocalOf (recorded);
    const auto tracktionTakes = recorded.getNumTakes (false);

    if (tracktionTakes > 1)
    {
        for (int i = 0; i < tracktionTakes; ++i)
        {
            recorded.setCurrentTake (i);
            passes.add (contentOf (recorded.getSequence(), vocal));
        }
        recorded.clearTakes();
    }
    else
    {
        passes.add (contentOf (recorded.getSequence(), vocal));
    }

    if (auto under = takeOverUnder (recorded))
        passes.insert (0, *under);

    setTakes (recorded, passes, passes.size() - 1, um);
}

juce::var toJson (const te::MidiClip& clip)
{
    if (count (clip) < 2)
        return {};

    auto* object = new juce::DynamicObject();
    object->setProperty ("takes", contentsOf (clip));
    object->setProperty ("take", current (clip));
    return juce::var (object);
}

void fromJson (te::MidiClip& clip, const juce::var& takes, const juce::var& playing)
{
    auto* list = takes.getArray();
    if (list == nullptr)
        return;

    juce::Array<juce::var> contents;
    for (const auto& t : *list)
        if (t.isObject())
            contents.add (t);

    if (contents.size() > 1)
        setTakes (clip, contents, (int) number (playing, contents.size() - 1.0), nullptr);
}

} // namespace label::miditakes
