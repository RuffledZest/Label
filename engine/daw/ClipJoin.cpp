#include "daw/ClipJoin.h"
#include "daw/ClipLoop.h"
#include "daw/ClipEdits.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Controllers.h"
#include "daw/MidiTakes.h"
#include "daw/PitchEdits.h"
#include "daw/Takes.h"
#include "daw/Vocals.h"
#include "daw/WarpMarkers.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace label::clipjoin
{

namespace
{
    constexpr double sameTime = 0.001; // seconds

    void sortByStart (juce::Array<te::Clip*>& clips)
    {
        std::stable_sort (clips.begin(), clips.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
    }

    bool closeTo (double a, double b, double by = 1.0e-6)     { return std::abs (a - b) <= by; }

    /** Two pieces of one recording, the second going on exactly where the first stops. */
    bool continues (const te::WaveAudioClip& a, const te::WaveAudioClip& b)
    {
        const auto first = a.getPosition(), second = b.getPosition();

        if (! closeTo (first.getEnd().inSeconds(), second.getStart().inSeconds(), sameTime)
            || ! closeTo ((first.getOffset() + first.getLength()).inSeconds(), second.getOffset().inSeconds(), sameTime))
            return false;

        if (pitchedits::originalOf (a) != pitchedits::originalOf (b) || a.getIsReversed() != b.getIsReversed()
            || ! closeTo (a.getGainDB(), b.getGainDB(), 0.001) || a.isMuted() != b.isMuted()
            || cliptempo::follows (a) != cliptempo::follows (b) || ! closeTo (cliptempo::bpmOf (a), cliptempo::bpmOf (b))
            || ! closeTo (clipstretch::speedOf (a), clipstretch::speedOf (b)) || ! closeTo (clipstretch::pitchOf (a), clipstretch::pitchOf (b))
            || clipstretch::qualityOf (a) != clipstretch::qualityOf (b))
            return false;

        const auto markersA = warp::savedOf (a), markersB = warp::savedOf (b);
        const auto editsA = pitchedits::editsOf (a), editsB = pitchedits::editsOf (b);
        return std::equal (markersA.begin(), markersA.end(), markersB.begin(), markersB.end(),
                           [] (const auto& x, const auto& y) { return closeTo (x.source, y.source) && closeTo (x.at, y.at); })
            && std::equal (editsA.begin(), editsA.end(), editsB.begin(), editsB.end(),
                           [] (const auto& x, const auto& y) { return closeTo (x.start, y.start) && closeTo (x.end, y.end)
                                                                   && closeTo (x.semitones, y.semitones) && closeTo (x.drift, y.drift); });
    }

    struct Heard
    {
        te::MidiNote note;      // a copy with everything on it (lyric, expression, sounds)
        double start, end;      // beats of the song
        double wholeStart;      // where the note itself starts, before its clip cut it
    };

    /** What MIDI clips play together, in beats from the first one's start. */
    struct Together
    {
        tracktion::TimePosition start, end;
        double origin = 0;                      // the start, in beats of the song
        std::vector<Heard> notes;
        juce::Array<juce::var> events;          // as miditakes::eventsOf
        int mostInLane = 0;
        std::array<vocals::BeatCurve, (size_t) vocal::Param::count> curves;
    };

    /** The same note but for where it is: a note given another lyric or velocity after the split is
        a note of its own. */
    bool alike (const te::MidiNote& a, const te::MidiNote& b)
    {
        const auto bare = [] (const te::MidiNote& n)
        {
            auto copy = n.state.createCopy();
            copy.removeProperty (te::IDs::b, nullptr);
            copy.removeProperty (te::IDs::l, nullptr);
            return copy;
        };
        return bare (a).isEquivalentTo (bare (b));
    }

    Together together (const juce::Array<te::Clip*>& clips)
    {
        auto& tempo = clips.getFirst()->edit.tempoSequence;
        const auto beatAt = [&tempo] (tracktion::TimePosition t) { return tempo.toBeats (t).inBeats(); };

        Together all;
        all.start = clips.getFirst()->getPosition().getStart();
        all.end = clips.getFirst()->getPosition().getEnd();
        all.origin = beatAt (all.start);
        const auto origin = all.origin;
        std::map<int, int> inLane;

        for (auto* clip : clips)
        {
            auto& midi = *dynamic_cast<te::MidiClip*> (clip);
            const auto visible = midi.getPosition().time;
            const auto from = beatAt (visible.getStart()), to = beatAt (visible.getEnd());
            all.end = juce::jmax (all.end, visible.getEnd());

            // The clip's own beats, as beats of the song.
            const auto shift = from - midi.getContentBeatAtTime (visible.getStart()).inBeats();

            for (auto* note : midi.getSequence().getNotes())
            {
                const auto whole = note->getStartBeat().inBeats() + shift;
                const auto a = juce::jmax (whole, from), b = juce::jmin (whole + note->getLengthBeats().inBeats(), to);
                if (b - a < 1.0e-4)
                    continue;

                // The rest of a note the clips' edge cut in two: one note again.
                if (whole < from - 1.0e-6)
                {
                    const auto cut = std::find_if (all.notes.begin(), all.notes.end(), [&] (const Heard& h)
                    {
                        return closeTo (h.end, from, 1.0e-4) && closeTo (h.wholeStart, whole, 1.0e-4) && alike (h.note, *note);
                    });
                    if (cut != all.notes.end())
                    {
                        cut->end = b;
                        continue;
                    }
                }

                all.notes.push_back ({ te::MidiNote (note->state.createCopy()), a, b, whole });
            }

            // Controller events, shown in a lane or not (aftertouch): the ones heard, starting from
            // the values in effect. Each kind is a type, and for poly aftertouch a note.
            using Kind = std::pair<int, int>;
            const auto events = miditakes::eventsOf (midi.getSequence());
            std::map<Kind, std::pair<double, int>> inEffect; // the latest before the clip's start: beat, value
            std::set<Kind> atStart;
            juce::Array<juce::var> heard;
            const auto add = [&inLane] (juce::Array<juce::var>& list, double beat, Kind kind, int value)
            {
                list.add (beat, kind.first, value, kind.second);
                ++inLane[kind.first];
            };

            for (int i = 0; i + 3 < events.size(); i += 4)
            {
                const auto beat = (double) events[i] + shift;
                const Kind kind { (int) events[i + 1], (int) events[i + 3] };
                if (beat < from - 1.0e-6)
                {
                    if (const auto found = inEffect.find (kind); found == inEffect.end() || beat >= found->second.first)
                        inEffect[kind] = { beat, (int) events[i + 2] };
                }
                else if (beat < to)
                {
                    if (closeTo (beat, from))
                        atStart.insert (kind);
                    add (heard, juce::jmax (0.0, beat - origin), kind, (int) events[i + 2]);
                }
            }
            for (const auto& [kind, latest] : inEffect)
                if (atStart.count (kind) == 0)
                    add (all.events, from - origin, kind, latest.second);
            all.events.addArray (heard);

            // Vocal curves: 0 outside their points, so one that crosses the clip's edge gets a point
            // on it and a 0 just beyond (as vocals::expressionOf plays it).
            for (size_t p = 0; p < all.curves.size(); ++p)
            {
                const auto points = vocals::curveOf (midi, (vocal::Param) p);
                if (points.empty())
                    continue;

                vocal::Curve curve;
                for (const auto& [beat, value] : points)
                    curve.points.emplace_back (beat + shift, value);

                auto& out = all.curves[p];
                constexpr double beyond = 0.002;
                if (points.front().first + shift < from)
                {
                    const auto value = curve.valueAt (from);
                    // Going on from the clip before at the same value: no gap between them.
                    if (out.size() >= 2 && closeTo (out.back().first, from - origin + beyond, 1.0e-4) && closeTo (out[out.size() - 2].second, value, 0.01))
                        out.resize (out.size() - 2);
                    else if (from - origin - beyond > 0.0)
                        out.emplace_back (from - origin - beyond, 0.0f);
                    out.emplace_back (from - origin, value);
                }
                for (const auto& [beat, value] : curve.points)
                    if (beat >= from && beat <= to)
                        out.emplace_back (beat - origin, value);
                if (points.back().first + shift > to)
                {
                    out.emplace_back (to - origin, curve.valueAt (to));
                    out.emplace_back (to - origin + beyond, 0.0f);
                }
            }
        }

        for (const auto& [type, count] : inLane)
            all.mostInLane = juce::jmax (all.mostInLane, count);
        return all;
    }

    te::Clip* joinMidi (const juce::Array<te::Clip*>& clips, juce::UndoManager* um)
    {
        const auto all = together (clips); // read before anything changes
        auto* target = dynamic_cast<te::MidiClip*> (clips.getFirst());
        target->setPosition ({ { all.start, all.end }, tracktion::TimeDuration() });

        auto& sequence = target->getSequence();
        sequence.removeAllNotes (um);
        for (const auto& h : all.notes)
            if (auto* note = sequence.addNote (h.note, um))
                note->setStartAndLength (tracktion::BeatPosition::fromBeats (h.start - all.origin), tracktion::BeatDuration::fromBeats (h.end - h.start), um);
        miditakes::setEvents (sequence, all.events, um);

        for (size_t p = 0; p < all.curves.size(); ++p)
            vocals::setCurve (*target, (vocal::Param) p, all.curves[p], um);

        return target;
    }

    te::Clip* joinAudio (const juce::Array<te::Clip*>& clips, juce::UndoManager* um)
    {
        auto* target = dynamic_cast<te::WaveAudioClip*> (clips.getFirst());
        auto* last = dynamic_cast<te::WaveAudioClip*> (clips.getLast());
        auto fades = clipedits::fadesOf (*target);
        const auto ending = clipedits::fadesOf (*last);
        fades.out = ending.out;
        fades.outCurve = ending.outCurve;

        const auto position = target->getPosition();
        target->setPosition ({ { position.getStart(), last->getPosition().getEnd() }, position.getOffset() });
        clipedits::setFades (*target, fades, um);
        return target;
    }
}

juce::String problemWith (const juce::Array<te::Clip*>& given)
{
    if (given.size() < 2)
        return "Select two or more clips on one track to join them.";

    auto clips = given;
    sortByStart (clips);
    int midi = 0;

    for (auto* clip : clips)
    {
        if (clip->getTrack() != clips.getFirst()->getTrack())
            return "Only clips on the same track can be joined.";
        if (takes::folderIdOf (*clip).isNotEmpty())
            return "Take folders can't be joined. Flatten them first (in the Takes editor).";
        if (cliploop::loops (*clip))
            return clip->getName() + " repeats. Choose Separate Repeats in its menu first.";
        midi += dynamic_cast<te::MidiClip*> (clip) != nullptr ? 1 : 0;
    }

    if (midi == clips.size())
    {
        for (auto* clip : clips)
        {
            const auto& one = *dynamic_cast<te::MidiClip*> (clip);
            const auto& first = *dynamic_cast<te::MidiClip*> (clips.getFirst());
            if (vocals::voicePathOf (one) != vocals::voicePathOf (first) || vocals::speakerOf (one) != vocals::speakerOf (first))
                return "These clips are sung by different voices, so they can't be one clip.";
            if (clip->isMuted() != clips.getFirst()->isMuted())
                return "Some of these clips are muted. Unmute them, or leave them out.";
            if (miditakes::count (*dynamic_cast<te::MidiClip*> (clip)) > 1)
                return clip->getName() + " has takes, and a joined clip has one. Choose Keep Only This Take in its takes menu first.";
        }

        if (together (clips).mostInLane > controllers::maxEvents)
            return "Together these clips have more controller events than one clip can hold (" + juce::String (controllers::maxEvents) + " in a lane).";
        return {};
    }

    if (midi > 0)
        return "Audio and MIDI clips can't be joined.";

    for (int i = 1; i < clips.size(); ++i)
    {
        auto* a = dynamic_cast<te::WaveAudioClip*> (clips[i - 1]);
        auto* b = dynamic_cast<te::WaveAudioClip*> (clips[i]);
        if (a == nullptr || b == nullptr || ! continues (*a, *b))
            return "These audio clips aren't pieces of one recording that follow each other, with the same settings. Bounce in Place (right-click the track) makes one file of a whole track.";
        if (clipedits::fadesOf (*a).out > 0 || clipedits::fadesOf (*b).in > 0)
            return "There's a fade between these clips, which one clip can't have. Remove it first.";
    }

    return {};
}

te::Clip* join (juce::Array<te::Clip*> clips, juce::UndoManager* um)
{
    if (problemWith (clips).isNotEmpty())
        return nullptr;

    sortByStart (clips);
    auto* joined = dynamic_cast<te::MidiClip*> (clips.getFirst()) != nullptr ? joinMidi (clips, um) : joinAudio (clips, um);

    for (auto* clip : clips)
        if (clip != joined)
            clip->removeFromParent();

    return joined;
}

} // namespace label::clipjoin
