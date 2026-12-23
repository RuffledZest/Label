#include "daw/MidiTakes.h"
#include "daw/ClipLoop.h"

#include "daw/Vocals.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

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

    /** Removes every child of this type from the note list, first one first. Tracktion finds a
        removed event by searching its own list from the start, so taking the first each time
        keeps that search one step; removing from the end (or through getControllerEvent, which
        re-sorts the whole list after every removal) took minutes for a dense pitch-bend lane. */
    void removeAll (te::MidiList& sequence, const juce::Identifier& type, juce::UndoManager* um)
    {
        auto& state = sequence.state;
        for (int i = 0; i < state.getNumChildren();)
            if (state.getChild (i).hasType (type))
                state.removeChild (i, um);
            else
                ++i;
    }

    /** A vocal clip's Vocal Editor curves as { name: [beat, value, ...] }; void when it has none. */
    juce::var curvesOf (const te::MidiClip& clip)
    {
        auto* object = new juce::DynamicObject();
        for (int p = 0; p < (int) vocal::Param::count; ++p)
        {
            juce::Array<juce::var> flat;
            for (const auto& [beat, value] : vocals::curveOf (clip, (vocal::Param) p))
            {
                flat.add (beat);
                flat.add (value);
            }
            if (! flat.isEmpty())
                object->setProperty (vocals::nameOf ((vocal::Param) p), flat);
        }
        return object->getProperties().isEmpty() ? juce::var() : juce::var (object);
    }

    void setCurves (te::MidiClip& clip, const juce::var& curves, juce::UndoManager* um)
    {
        for (int p = 0; p < (int) vocal::Param::count; ++p)
        {
            vocals::BeatCurve curve;
            if (auto* flat = curves[vocals::nameOf ((vocal::Param) p)].getArray())
                for (int i = 0; i + 1 < flat->size(); i += 2)
                    curve.emplace_back (number ((*flat)[i], 0.0), (float) number ((*flat)[i + 1], 0.0));
            vocals::setCurve (clip, (vocal::Param) p, std::move (curve), um);
        }
    }

    /** The playing take as it is now: the clip's notes and events, and its curves on a vocal track. */
    juce::var liveContent (const te::MidiClip& clip)
    {
        auto content = contentOf (clip.getSequence(), vocalOf (clip));
        if (vocalOf (clip))
            if (const auto curves = curvesOf (clip); ! curves.isVoid())
                content.getDynamicObject()->setProperty ("curves", curves);
        return content;
    }

    /** Makes `content` the clip's playing take: notes, events and (vocal track) curves. */
    void apply (te::MidiClip& clip, const juce::var& content, juce::UndoManager* um)
    {
        setContent (clip.getSequence(), content, um);
        if (vocalOf (clip))
            setCurves (clip, content["curves"], um);
    }

    /** What the other MIDI clips on the recorded clip's track play in its stretch, in its beats, as
        takes; those clips give that stretch up. One take when none of them has takes; when some
        do, take k holds each clip's take k (or its playing take once it has no more), so every
        take of every clip is kept. Empty when there are no such clips. */
    juce::Array<juce::var> takeOverUnder (te::MidiClip& recorded)
    {
        auto* track = recorded.getClipTrack();
        if (track == nullptr)
            return {};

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
            return {};

        int takesUnder = 1;
        for (auto* old : under)
            takesUnder = juce::jmax (takesUnder, count (*old));

        juce::Array<juce::var> result;
        for (int k = 0; k < takesUnder; ++k)
        {
            juce::Array<juce::var> notes;
            std::map<double, std::vector<std::array<int, 3>>> events;      // beat -> (type, value, metadata)
            std::map<juce::String, std::map<double, float>> curves;        // vocal: name -> beat -> value
            struct CurvePart { double from, to, shift; juce::var curves; }; // recorded clip's beats
            std::vector<CurvePart> curveParts;

            for (auto* old : under)
            {
                // This clip's take k (its playing take once it has no more), as a note list.
                const auto oldTakes = count (*old);
                const auto index = k < oldTakes ? k : current (*old);
                te::MidiList kept;
                const te::MidiList* sequence = &old->getSequenceLooped(); // with its repeats, if any
                juce::var oldCurves = vocal ? curvesOf (*old) : juce::var();
                if (oldTakes > 1 && index != current (*old))
                {
                    const auto content = stored (*old)["takes"][index];
                    setContent (kept, content, nullptr);
                    sequence = &kept;
                    oldCurves = content["curves"];
                }

                const auto heard = old->getPosition().time.getIntersectionWith (range);
                const auto heardStart = rounded (beatOf (heard.getStart()) - origin);

                for (auto* note : sequence->getNotes())
                {
                    const auto span = cliploop::loopedNoteTime (*note, *old).getIntersectionWith (heard);
                    if (span.getLength().inSeconds() < 0.005)
                        continue;
                    const auto start = beatOf (span.getStart()) - origin;
                    notes.add (noteJson (*note, start, beatOf (span.getEnd()) - origin - start, vocal));
                }

                // Events heard in the stretch, and for each kind the one in effect where this
                // clip starts being heard, placed there. A trimmed-off head counts: Tracktion
                // sends its values as the clip starts, and an export starts with them too.
                std::map<std::pair<int, int>, std::pair<double, int>> inEffect; // (type, metadata) -> (time, value)
                for (auto* e : sequence->getControllerEvents())
                {
                    const auto time = cliploop::loopedEventTime (*e, *old);
                    if (time < heard.getStart())
                    {
                        const auto key = std::make_pair (e->getType(), e->getMetadata());
                        if (auto found = inEffect.find (key); found == inEffect.end() || time.inSeconds() >= found->second.first)
                            inEffect[key] = { time.inSeconds(), e->getControllerValue() };
                    }
                    else if (time >= heard.getStart() && time < heard.getEnd())
                    {
                        events[rounded (beatOf (time) - origin)].push_back ({ e->getType(), e->getControllerValue(), e->getMetadata() });
                    }
                }
                for (const auto& [key, latest] : inEffect)
                {
                    auto& at = events[heardStart];
                    if (std::none_of (at.begin(), at.end(), [&] (const auto& e) { return e[0] == key.first && e[2] == key.second; }))
                        at.push_back ({ key.first, latest.second, key.second });
                }

                // Vocal curves: the points heard in the stretch, and the curve's value at its edges
                // (the end a hair inside, so a neighbour's start can differ). Drawn after every
                // clip is read: a clip without a curve holds 0 (no curve) there, never a
                // neighbour's value.
                if (vocal)
                    curveParts.push_back ({ beatOf (heard.getStart()) - origin, beatOf (heard.getEnd()) - origin,
                                            beatOf (old->getPosition().getStartOfSource()) - origin, oldCurves });
            }

            // Every curve any of the clips has: each clip's part of it (0 where it has none), and
            // 0 around them where no clip is heard.
            constexpr double hair = 1.0e-4;
            juce::StringArray names;
            for (const auto& part : curveParts)
                if (auto* object = part.curves.getDynamicObject())
                    for (const auto& [name, value] : object->getProperties())
                        if (value.isArray() && value.size() >= 2)
                            names.addIfNotAlreadyThere (name.toString());

            for (const auto& name : names)
            {
                auto& curve = curves[name];
                for (const auto& part : curveParts)
                {
                    std::vector<std::pair<double, float>> points;
                    if (auto* flat = part.curves[juce::Identifier (name)].getArray())
                        for (int i = 0; i + 1 < flat->size(); i += 2)
                            points.emplace_back (number ((*flat)[i], 0.0), (float) number ((*flat)[i + 1], 0.0));
                    std::stable_sort (points.begin(), points.end(), [] (const auto& x, const auto& y) { return x.first < y.first; });

                    // Points are in the old clip's beats: shift to the recorded clip's.
                    const auto at = [&] (double beat) -> float
                    {
                        if (points.empty()) return 0.0f;
                        if (beat <= points.front().first) return points.front().second;
                        if (beat >= points.back().first) return points.back().second;
                        for (size_t i = 1; i < points.size(); ++i)
                            if (beat <= points[i].first)
                            {
                                const auto& [b0, v0] = points[i - 1];
                                const auto& [b1, v1] = points[i];
                                return b1 > b0 ? v0 + (v1 - v0) * (float) ((beat - b0) / (b1 - b0)) : v1;
                            }
                        return points.back().second;
                    };

                    const auto from = part.from - part.shift;
                    const auto to = part.to - part.shift;
                    curve[rounded (part.from)] = at (from);
                    for (const auto& [beat, v] : points)
                        if (beat > from && beat < to - hair)
                            curve[rounded (beat + part.shift)] = v;
                    curve[rounded (part.to - hair)] = at (to - hair);
                }

                // Where no clip is heard: 0 (only where no clip's own point already is).
                for (const auto& part : curveParts)
                {
                    if (part.from - hair >= 0.0)
                        curve.emplace (rounded (part.from - hair), 0.0f);
                    curve.emplace (rounded (part.to), 0.0f);
                }
            }

            auto* content = new juce::DynamicObject();
            content->setProperty ("notes", notes);

            juce::Array<juce::var> flat;
            for (const auto& [beat, list] : events)
                for (const auto& e : list)
                {
                    flat.add (beat);
                    flat.add (e[0]);
                    flat.add (e[1]);
                    flat.add (e[2]);
                }
            content->setProperty ("events", flat);

            if (! curves.empty())
            {
                auto* object = new juce::DynamicObject();
                for (const auto& [name, points] : curves)
                {
                    juce::Array<juce::var> pairs;
                    for (const auto& [beat, v] : points)
                    {
                        pairs.add (beat);
                        pairs.add (v);
                    }
                    object->setProperty (name, pairs);
                }
                content->setProperty ("curves", juce::var (object));
            }

            result.add (juce::var (content));
        }

        for (auto* old : under)
            track->deleteRegionOfClip (old, range, nullptr);
        for (auto* clip : track->getClips())
            cliploop::tidy (*clip); // what is left of one that repeats

        return result;
    }
}

namespace
{
    // The stored takes are parsed once per call that needs them (a dense take is a lot of JSON).
    int countIn (const juce::var& takes)
    {
        const auto list = takes["takes"];
        return list.isArray() && list.size() > 1 ? list.size() : 1;
    }

    int currentIn (const juce::var& takes)
    {
        const auto total = countIn (takes);
        return total > 1 ? juce::jlimit (0, total - 1, (int) number (takes["take"], 0)) : 0;
    }

    juce::Array<juce::var> contentsIn (const te::MidiClip& clip, const juce::var& takes)
    {
        const auto live = liveContent (clip);
        if (countIn (takes) < 2)
            return { live };

        juce::Array<juce::var> out (*takes["takes"].getArray());
        out.set (currentIn (takes), live);
        return out;
    }
}

int count (const te::MidiClip& clip)
{
    return countIn (stored (clip));
}

int current (const te::MidiClip& clip)
{
    return currentIn (stored (clip));
}

Summary summaryOf (const te::MidiClip& clip)
{
    const auto takes = stored (clip);
    return { countIn (takes), currentIn (takes) };
}

juce::var eventsOf (const te::MidiList& sequence)
{
    juce::Array<juce::var> flat;
    for (auto* e : sequence.getControllerEvents())
    {
        flat.add (e->getBeatPosition().inBeats());
        flat.add (e->getType());
        flat.add (e->getControllerValue());
        flat.add (e->getMetadata());
    }
    return flat;
}

void setEvents (te::MidiList& sequence, const juce::var& events, juce::UndoManager* um)
{
    // Every controller event goes (shown in a lane or not), then the new ones come,
    // added to the list's state directly: Tracktion's addControllerEvent looks each new event up
    // among all of them to return it, which nobody here needs.
    removeAll (sequence, te::IDs::CONTROL, um);

    if (auto* flat = events.getArray())
        for (int i = 0; i + 3 < flat->size(); i += 4)
            sequence.state.addChild (te::MidiControllerEvent::createControllerEvent (
                                         tracktion::BeatPosition::fromBeats (juce::jmax (0.0, number ((*flat)[i], 0.0))),
                                         (int) number ((*flat)[i + 1], 0.0), (int) number ((*flat)[i + 2], 0.0),
                                         (int) number ((*flat)[i + 3], 0.0)),
                                     -1, um);
}

juce::var contentOf (const te::MidiList& sequence, bool vocal)
{
    juce::Array<juce::var> notes;
    for (auto* note : sequence.getNotes())
        notes.add (noteJson (*note, note->getStartBeat().inBeats(), note->getLengthBeats().inBeats(), vocal));

    auto* content = new juce::DynamicObject();
    content->setProperty ("notes", notes);
    content->setProperty ("events", eventsOf (sequence));
    return juce::var (content);
}

void setContent (te::MidiList& sequence, const juce::var& content, juce::UndoManager* um)
{
    removeAll (sequence, te::IDs::NOTE, um);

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

    setEvents (sequence, content["events"], um);
}

juce::Array<juce::var> contentsOf (const te::MidiClip& clip)
{
    return contentsIn (clip, stored (clip));
}

void setTakes (te::MidiClip& clip, const juce::Array<juce::var>& given, int playing, juce::UndoManager* um)
{
    if (given.isEmpty())
        return;

    const auto& contents = given;
    playing = juce::jlimit (0, contents.size() - 1, playing);

    apply (clip, contents[playing], um);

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
    const auto takes = stored (clip);
    if (! juce::isPositiveAndBelow (index, countIn (takes)))
        return false;

    if (index != currentIn (takes))
        setTakes (clip, contentsIn (clip, takes), index, um);

    return true;
}

juce::String remove (te::MidiClip& clip, int index, juce::UndoManager* um)
{
    const auto takes = stored (clip);
    const auto total = countIn (takes);
    if (total < 2)
        return "This clip has no other takes.";
    if (! juce::isPositiveAndBelow (index, total))
        return "That take doesn't exist.";

    auto contents = contentsIn (clip, takes);
    const auto playing = currentIn (takes);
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

    // A long jam keeps its newest maxTakes passes; what was there before is always kept.
    if (passes.size() > maxTakes)
        passes.removeRange (0, passes.size() - maxTakes);

    const auto under = takeOverUnder (recorded);
    passes.insertArray (0, under.begin(), under.size());

    setTakes (recorded, passes, passes.size() - 1, um);
}

juce::var toJson (const te::MidiClip& clip)
{
    const auto takes = stored (clip);
    if (countIn (takes) < 2)
        return {};

    auto* object = new juce::DynamicObject();
    object->setProperty ("takes", contentsIn (clip, takes));
    object->setProperty ("take", currentIn (takes));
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
