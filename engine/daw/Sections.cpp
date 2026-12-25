#include "daw/Sections.h"
#include "daw/ClipLoop.h"

#include "daw/Automation.h"
#include "daw/ClipEdits.h"
#include "daw/Markers.h"
#include "daw/SongEnd.h"
#include "daw/Takes.h"
#include "daw/Tempo.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace label::sections
{

namespace
{
    /** Beats closer than this are the same place. */
    constexpr double eps = 1.0e-6;
    /** An automation jump at a section's edge: the old value up to here before the edge (beats). */
    constexpr double jumpBeats = 1.0 / 256.0;

    tracktion::BeatPosition beats (double b)    { return tracktion::BeatPosition::fromBeats (b); }

    double beatOf (const te::Edit& edit, double seconds)
    {
        return edit.tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (seconds)).inBeats();
    }

    double timeOf (const te::Edit& edit, double beat)
    {
        return edit.tempoSequence.toTime (beats (beat)).inSeconds();
    }

    bool isFolderClip (const te::Clip& clip)    { return takes::folderIdOf (clip).isNotEmpty(); }

    /** Every ordinary clip (not one playing a take folder) on every track. */
    std::vector<te::Clip*> clipsOf (te::Edit& edit)
    {
        std::vector<te::Clip*> out;
        for (auto* track : te::getAudioTracks (edit))
            for (auto* clip : track->getClips())
                if (! isFolderClip (*clip))
                    out.push_back (clip);
        return out;
    }

    /** Every parameter that can have a curve: the tracks', the folders' and the master's. */
    juce::Array<te::AutomatableParameter*> parametersOf (te::Edit& edit)
    {
        juce::Array<te::AutomatableParameter*> out;
        for (auto* track : te::getAudioTracks (edit))
            out.addArray (automation::parametersOf (*track));
        for (auto* folder : te::getTracksOfType<te::FolderTrack> (edit, true))
            out.addArray (automation::folderParameters (*folder));
        out.addArray (automation::masterParameters (edit));
        return out;
    }

    /** Cuts every clip and take folder that crosses a beat in two there. */
    void splitAt (te::Edit& edit, double at)
    {
        auto& um = edit.getUndoManager();
        const auto t = timeOf (edit, at);

        for (auto* clip : clipsOf (edit))
        {
            const auto range = clip->getPosition().time;
            const auto start = beatOf (edit, range.getStart().inSeconds()), end = beatOf (edit, range.getEnd().inSeconds());

            if (start < at - eps && end > at + eps)
                if (auto* track = dynamic_cast<te::ClipTrack*> (clip->getTrack()))
                    if (auto* right = track->splitClip (*clip, tracktion::TimePosition::fromSeconds (t)))
                    {
                        if (auto* l = dynamic_cast<te::AudioClipBase*> (clip))
                            if (auto* r = dynamic_cast<te::AudioClipBase*> (right))
                                clipedits::afterSplit (*l, *r, &um);
                        cliploop::tidy (*clip);
                        cliploop::tidy (*right);
                    }
        }

        for (auto* track : te::getAudioTracks (edit))
            for (const auto& folder : takes::foldersOf (*track))
                if (folder.start < t - 1.0e-6 && folder.end > t + 1.0e-6)
                {
                    auto right = takes::trimmed (folder, t, folder.end);
                    right.id = takes::newId (edit);
                    takes::store (*track, takes::trimmed (folder, folder.start, t), &um);
                    takes::store (*track, right, &um);
                }
    }

    /** A clip as beats, to put back once the tempo map is rebuilt. */
    struct Placed
    {
        te::Clip::Ptr clip;
        double start = 0, end = 0;  // beats, where it goes
        double contentOffset = 0;   // beats into its content at its start (MIDI)
        bool audio = false;         // audio keeps its length in seconds; MIDI its length in beats
    };

    /** A take folder as beats. */
    struct PlacedFolder
    {
        te::AudioTrack* track = nullptr;
        takes::Folder folder;
        double start = 0;   // beats, where it goes
        bool twin = false;  // a copy (always stored), or the original (stored only if it moves)
    };

    struct Point
    {
        double beat;
        float value, curve;
    };

    struct Lane
    {
        te::AutomatableParameter* param;
        std::vector<Point> points;
    };

    /** Where every beat of the old song goes: the same, shifted, or (nullopt) gone. Copies are
        made separately. */
    using Mapping = std::function<std::optional<double> (double)>;

    /** A copy of [from.start, from.end) to put at `to` (beats), if any. */
    struct Copy
    {
        Span from;
        double to = 0;
        bool active = false;

        bool contains (double b) const    { return active && b >= from.start - eps && b < from.end - eps; }
        double map (double b) const       { return to + (b - from.start); }
    };

    /** A tempo, and whether it glides to the next one. */
    struct Tempo
    {
        double bpm = 120;
        bool ramp = false;
        bool operator== (const Tempo&) const = default;
    };

    /** The tempo that plays on from a beat (part way through a ramp: what is left of it). */
    Tempo tempoAt (const std::vector<tempo::Change>& changes, double beat)
    {
        bool ramp = false;
        for (const auto& c : changes)
            if (c.beat <= beat + eps)
                ramp = c.ramp;
        return { tempo::bpmAt (changes, beat), ramp };
    }

    /** Where a ramp leads up to an edge: the tempo it has reached just before it, as a change
        `tempo::minGapBeats` before the edge, so it isn't bent towards what comes next there. */
    std::optional<std::pair<double, Tempo>> rampInto (const std::vector<tempo::Change>& changes, double edge, double newEdge, double nextBpm)
    {
        const auto before = edge - tempo::minGapBeats;
        const auto* from = &changes.front();
        for (const auto& c : changes)
            if (c.beat < edge - eps)
                from = &c;

        if (! from->ramp || from->beat > before - tempo::minGapBeats)
            return {};

        // What the ramp comes to at the edge itself, whatever starts there.
        const auto slope = (tempo::bpmAt (changes, before) - from->bpm) / (before - from->beat);
        if (std::abs (from->bpm + slope * (edge - from->beat) - nextBpm) < 1.0e-6)
            return {}; // it leads there anyway

        return std::pair { newEdge - tempo::minGapBeats, Tempo { tempo::bpmAt (changes, before), false } };
    }

    /** A change that changes nothing: the same as the one before it. (At the end of a ramp it does.) */
    bool repeats (const Tempo& a, const Tempo& b)   { return a == b && ! a.ramp; }
    bool repeats (int a, int b)                     { return a == b; }

    int numeratorAt (const std::vector<tempo::Meter>& meters, double beat)
    {
        int n = meters.front().numerator;
        for (const auto& m : meters)
            if (m.beat <= beat + eps)
                n = m.numerator;
        return n;
    }

    /** Builds a list of (beat, value) changes after the edit: mapped ones, copied ones, the value
        the copy starts with at its start, the value that resumes after it, then tidied (sorted,
        no two at one beat, none repeating the one before). */
    template <typename Value>
    std::vector<std::pair<double, Value>> rebuild (const std::vector<std::pair<double, Value>>& old, const Mapping& map, const Copy& copy,
                                                   std::function<Value (double)> valueAt, const std::vector<std::pair<double, Value>>& extra)
    {
        std::vector<std::pair<double, Value>> out;

        for (const auto& [beat, value] : old)
            if (const auto to = map (beat))
                out.emplace_back (*to, value);

        if (copy.active)
        {
            out.emplace_back (copy.to, valueAt (copy.from.start));
            for (const auto& [beat, value] : old)
                if (copy.contains (beat) && beat > copy.from.start + eps)
                    out.emplace_back (copy.map (beat), value);
        }

        out.insert (out.end(), extra.begin(), extra.end());

        // Later entries at a beat win (the copy's start over what was mapped there, the
        // resumed value over the copy's last).
        std::stable_sort (out.begin(), out.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<std::pair<double, Value>> tidy;
        for (const auto& e : out)
        {
            if (! tidy.empty() && std::abs (tidy.back().first - e.first) < eps)
                tidy.back() = e;
            else
                tidy.push_back (e);
        }

        std::vector<std::pair<double, Value>> kept;
        for (const auto& e : tidy)
            if (kept.empty() || ! repeats (kept.back().second, e.second))
                kept.push_back (e);

        if (! kept.empty())
            kept.front().first = 0;
        return kept;
    }

    /** The whole edit: cut, then everything to its new beat, the copy made, the maps rebuilt,
        and everything put at its new time. `cuts` are where to cut first; `map` gives each old
        beat its new one (none: deleted); `removed` is the span taken out, if any. */
    juce::String apply (te::Edit& edit, std::vector<double> cuts, const Mapping& map, const Copy& copy,
                        std::optional<Span> removed)
    {
        auto& um = edit.getUndoManager();

        for (auto at : cuts)
            splitAt (edit, at);

        // ---- Everything as beats, in the song as it is now -------------------------------
        std::vector<Placed> placed;
        std::vector<te::Clip::Ptr> deleted;

        for (auto* clip : clipsOf (edit))
        {
            const auto pos = clip->getPosition();
            const auto start = beatOf (edit, pos.getStart().inSeconds()), end = beatOf (edit, pos.getEnd().inSeconds());
            const auto audio = dynamic_cast<te::AudioClipBase*> (clip) != nullptr;
            const auto content = clip->getContentBeatAtTime (pos.getStart()).inBeats();

            if (copy.contains (start))
                if (auto twin = te::duplicateClip (*clip))
                    placed.push_back ({ twin, copy.map (start), copy.map (end), content, audio });

            if (const auto to = map (start))
                placed.push_back ({ clip, *to, *to + (end - start), content, audio });
            else
                deleted.push_back (clip);
        }

        std::vector<PlacedFolder> folders;
        std::vector<juce::String> deletedFolders;

        for (auto* track : te::getAudioTracks (edit))
            for (const auto& folder : takes::foldersOf (*track))
            {
                const auto start = beatOf (edit, folder.start);

                if (copy.contains (start))
                {
                    auto twin = folder;
                    twin.id = takes::newId (edit);
                    folders.push_back ({ track, twin, copy.map (start), true });
                }

                if (const auto to = map (start))
                    folders.push_back ({ track, folder, *to, false });
                else
                    deletedFolders.push_back (folder.id);
            }

        std::vector<Lane> lanes;
        for (auto* param : parametersOf (edit))
        {
            const auto flat = automation::pointsOf (*param);
            auto* list = flat.getArray();
            if (list == nullptr || list->isEmpty())
                continue;

            Lane lane { param, {} };
            for (int i = 0; i + 2 < list->size(); i += 3)
                lane.points.push_back ({ beatOf (edit, (double) list->getReference (i)), (float) (double) list->getReference (i + 1),
                                         (float) (double) list->getReference (i + 2) });

            // The curve's shape at the edges, held by points there.
            const auto valueAt = [&] (double beat) { return te::getValueAt (*param, tracktion::TimePosition::fromSeconds (timeOf (edit, beat))); };
            std::vector<Point> next;
            for (const auto& p : lane.points)
                if (const auto to = map (p.beat))
                    next.push_back ({ *to, p.value, p.curve });

            if (copy.active)
            {
                const auto end = copy.to + copy.from.length();
                if (copy.to > jumpBeats) // what led up to the gap keeps its shape
                    next.push_back ({ copy.to - jumpBeats, valueAt (copy.to - jumpBeats), 0 });
                next.push_back ({ copy.to, valueAt (copy.from.start), 0 });
                for (const auto& p : lane.points)
                    if (copy.contains (p.beat))
                        next.push_back ({ copy.map (p.beat), p.value, p.curve });
                next.push_back ({ end - jumpBeats, valueAt (copy.from.end - jumpBeats), 0 });
                next.push_back ({ end, valueAt (copy.to), 0 }); // what was at the gap carries on after it
            }

            if (removed.has_value())
            {
                if (removed->start > jumpBeats)
                    next.push_back ({ removed->start - jumpBeats, valueAt (removed->start - jumpBeats), 0 });
                next.push_back ({ removed->start, valueAt (removed->end), 0 });
            }

            std::stable_sort (next.begin(), next.end(), [] (const Point& a, const Point& b) { return a.beat < b.beat; });
            lane.points = std::move (next);
            lanes.push_back (std::move (lane));
        }

        // Tempo and time signatures, as (beat, value) lists.
        const auto oldTempos = tempo::changesOf (edit);
        const auto oldMeters = tempo::metersOf (edit);
        const auto denominator = tempo::denominatorOf (edit);

        std::vector<std::pair<double, Tempo>> tempoList;
        for (const auto& c : oldTempos)
            tempoList.emplace_back (c.beat, Tempo { c.bpm, c.ramp });
        std::vector<std::pair<double, int>> meterList;
        for (const auto& m : oldMeters)
            meterList.emplace_back (m.beat, m.numerator);

        // After a copy, what was playing at the gap resumes; after a removal, what played at its end.
        std::vector<std::pair<double, Tempo>> tempoAfter;
        std::vector<std::pair<double, int>> meterAfter;
        const auto holdRamp = [&] (double edge, double newEdge, double nextBpm)
        {
            if (const auto hold = rampInto (oldTempos, edge, newEdge, nextBpm))
                tempoAfter.push_back (*hold);
        };
        if (copy.active)
        {
            const auto end = copy.to + copy.from.length();
            tempoAfter = { { end, tempoAt (oldTempos, copy.to) } };
            meterAfter = { { end, numeratorAt (oldMeters, copy.to) } };
            holdRamp (copy.to, copy.to, tempoAt (oldTempos, copy.from.start).bpm);
            holdRamp (copy.from.end, end, tempoAt (oldTempos, copy.to).bpm);
        }
        if (removed.has_value())
        {
            tempoAfter = { { removed->start, tempoAt (oldTempos, removed->end) } };
            meterAfter = { { removed->start, numeratorAt (oldMeters, removed->end) } };
            holdRamp (removed->start, removed->start, tempoAt (oldTempos, removed->end).bpm);
        }

        const auto newTempos = rebuild<Tempo> (tempoList, map, copy, [&] (double b) { return tempoAt (oldTempos, b); }, tempoAfter);
        const auto newMeters = rebuild<int> (meterList, map, copy, [&] (double b) { return numeratorAt (oldMeters, b); }, meterAfter);

        // Markers, end marker.
        std::vector<markers::Marker> markerList;
        for (const auto& m : markers::listOf (edit))
        {
            if (copy.contains (m.beat))
                markerList.push_back ({ {}, copy.map (m.beat), m.name, m.colour });
            if (const auto to = map (m.beat))
                markerList.push_back ({ m.id, *to, m.name, m.colour });
        }

        std::optional<double> endBeat;
        if (const auto end = songend::manualEnd (edit))
        {
            const auto b = beatOf (edit, *end);
            endBeat = map (b).value_or (removed.has_value() ? removed->start : b);
        }

        // ---- The new song --------------------------------------------------------------------
        for (auto& clip : deleted)
            clip->removeFromParent();
        for (const auto& id : deletedFolders)
            takes::remove (edit, id, &um);

        {
            std::vector<tempo::Change> changes;
            for (const auto& [beat, t] : newTempos)
                changes.push_back ({ beat, t.bpm, t.ramp });
            tempo::setChanges (edit, std::move (changes));

            std::vector<tempo::Meter> meters;
            for (const auto& [beat, numerator] : newMeters)
                meters.push_back ({ beat, numerator });
            tempo::setMeters (edit, std::move (meters), denominator);
        }

        for (auto& p : placed)
        {
            const auto start = tracktion::TimePosition::fromSeconds (timeOf (edit, p.start));

            if (p.audio)
            {
                p.clip->setStart (start, false, true);
                continue;
            }

            // MIDI: its length and the beat its content starts on stay in beats.
            const auto end = tracktion::TimePosition::fromSeconds (timeOf (edit, p.end));
            const auto offset = start - tracktion::TimePosition::fromSeconds (timeOf (edit, p.start - p.contentOffset));
            p.clip->setPosition ({ { start, end }, offset });
        }

        for (auto& f : folders)
        {
            const auto dt = timeOf (edit, f.start) - f.folder.start;
            if (f.twin || std::abs (dt) > 1.0e-9)
                takes::store (*f.track, takes::shifted (f.folder, dt), &um);
        }

        for (const auto& lane : lanes)
        {
            juce::Array<juce::var> flat;
            for (const auto& p : lane.points)
            {
                flat.add (timeOf (edit, p.beat));
                flat.add (p.value);
                flat.add (p.curve);
            }
            automation::setPoints (*lane.param, flat, &um);
        }

        markers::setAll (edit, std::move (markerList), &um);

        if (endBeat.has_value())
            songend::setManualEnd (edit, timeOf (edit, std::max (0.0, *endBeat)), &um);

        return {};
    }

    /** Whether a beat sits on a bar line. */
    bool onBarLine (const std::vector<tempo::Meter>& meters, double beat)
    {
        const auto* m = &meters.front();
        for (const auto& x : meters)
            if (x.beat <= beat + eps)
                m = &x;
        const auto bars = (beat - m->beat) / m->numerator;
        return std::abs (bars - std::round (bars)) < 1.0e-6;
    }

    /** The first bar line at or after a beat. */
    double barCeil (const std::vector<tempo::Meter>& meters, double beat)
    {
        const auto* m = &meters.front();
        for (const auto& x : meters)
            if (x.beat <= beat + eps)
                m = &x;
        return m->beat + std::ceil ((beat - m->beat) / m->numerator - 1.0e-6) * m->numerator;
    }

    /** With time-signature changes, sections go from bar line to bar line (else the bars after
        them would no longer line up). */
    juce::String checkBars (const te::Edit& edit, std::initializer_list<double> points)
    {
        const auto meters = tempo::metersOf (edit);
        if (meters.size() < 2)
            return {};
        for (auto b : points)
            if (! onBarLine (meters, b))
                return "This song has time signature changes, so a section has to start and end on a bar line. Move its markers onto bar lines first.";
        return {};
    }

    /** Where the song's content ends (beats): the last clip's or take folder's end. */
    double contentEnd (te::Edit& edit)
    {
        double end = 0;
        for (auto* clip : clipsOf (edit))
            end = std::max (end, beatOf (edit, clip->getPosition().getEnd().inSeconds()));
        for (auto* track : te::getAudioTracks (edit))
            for (const auto& f : takes::foldersOf (*track))
                end = std::max (end, beatOf (edit, f.end));
        return end;
    }
}

std::optional<Span> ofMarker (const te::Edit& edit, const juce::String& markerId, juce::String& why)
{
    const auto list = markers::listOf (edit);
    const auto it = std::find_if (list.begin(), list.end(), [&] (const markers::Marker& m) { return m.id == markerId; });

    if (it == list.end())
    {
        why = "That marker no longer exists.";
        return std::nullopt;
    }

    if (std::next (it) != list.end())
        return Span { it->beat, std::next (it)->beat };

    const auto end = barCeil (tempo::metersOf (edit), contentEnd (const_cast<te::Edit&> (edit)));
    if (end <= it->beat + eps)
    {
        why = "Nothing comes after this marker, so its section is empty.";
        return std::nullopt;
    }

    return Span { it->beat, end };
}

juce::String insertCopy (te::Edit& edit, Span span, double at)
{
    if (span.length() <= eps || span.start < 0 || ! std::isfinite (at) || at < 0)
        return "That section is empty.";
    if (at > span.start + eps && at < span.end - eps)
        return "A section can't go inside itself.";
    if (const auto why = checkBars (edit, { span.start, span.end, at }); why.isNotEmpty())
        return why;

    const auto length = span.length();
    const Mapping map = [=] (double b) -> std::optional<double> { return b >= at - eps ? b + length : b; };
    return apply (edit, { span.start, span.end, at }, map, Copy { span, at, true }, std::nullopt);
}

juce::String removeSpan (te::Edit& edit, Span span)
{
    if (span.length() <= eps || span.start < 0)
        return "That section is empty.";
    if (const auto why = checkBars (edit, { span.start, span.end }); why.isNotEmpty())
        return why;

    const auto length = span.length();
    const Mapping map = [=] (double b) -> std::optional<double>
    {
        if (b >= span.end - eps)
            return b - length;
        if (b >= span.start - eps)
            return std::nullopt;
        return b;
    };
    return apply (edit, { span.start, span.end }, map, Copy {}, span);
}

juce::String duplicate (te::Edit& edit, const juce::String& markerId)
{
    juce::String why;
    const auto span = ofMarker (edit, markerId, why);
    return span.has_value() ? insertCopy (edit, *span, span->end) : why;
}

juce::String remove (te::Edit& edit, const juce::String& markerId)
{
    juce::String why;
    const auto span = ofMarker (edit, markerId, why);
    return span.has_value() ? removeSpan (edit, *span) : why;
}

juce::String move (te::Edit& edit, const juce::String& markerId, const juce::String& beforeMarkerId)
{
    juce::String why;
    const auto span = ofMarker (edit, markerId, why);
    if (! span.has_value())
        return why;

    double at = 0;
    if (beforeMarkerId.isEmpty())
    {
        at = std::max (span->end, barCeil (tempo::metersOf (edit), contentEnd (edit)));
    }
    else
    {
        const auto list = markers::listOf (edit);
        const auto it = std::find_if (list.begin(), list.end(), [&] (const markers::Marker& m) { return m.id == beforeMarkerId; });
        if (it == list.end())
            return "That marker no longer exists.";
        at = it->beat;
    }

    if (std::abs (at - span->start) < eps || std::abs (at - span->end) < eps)
        return {}; // already there

    if (const auto problem = insertCopy (edit, *span, at); problem.isNotEmpty())
        return problem;

    // The original, where the copy's gap left it.
    const auto shift = at <= span->start + eps ? span->length() : 0.0;
    return removeSpan (edit, { span->start + shift, span->end + shift });
}

} // namespace label::sections
