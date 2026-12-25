#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <vector>

/** Seconds and beats on the song's tempo map, for the AI assistant (tools and context).

    The song state (Session's project.state) gives clip positions in seconds and the tempo map as
    `tempos`: [{ beat, bpm, time }], first at beat 0 (engine/daw/Tempo.h). The tools talk in beats
    and bars, so every conversion goes through the map, as the UI's ui/src/arrange/time.ts does.

    A beat is the time signature's denominator note and a tempo is in quarter notes per minute,
    so one beat lasts (60 / bpm) * (4 / denominator) seconds. Each change is a jump (no ramps).
    A state without `tempos` (an older Label, or a test) is one tempo: `bpm`.

    Bars follow `timeSignatures` (arranging step 2): [{ beat, numerator }], first at beat 0; a
    change sets how many beats its bars have (the beat note is the song's own throughout). A
    state without them counts every bar in `timeSignature`. */
namespace label::ai
{

class SongTime
{
public:
    explicit SongTime (const juce::var& song)
    {
        const auto& sig = song["timeSignature"];
        perBar = sig.size() > 0 && (int) sig[0] > 0 ? (int) sig[0] : 4;
        const auto denominator = sig.size() > 1 && (int) sig[1] > 0 ? (int) sig[1] : 4;
        const auto beatLength = [denominator] (double bpm) { return (60.0 / bpm) * (4.0 / denominator); };

        const auto firstBpm = (double) song["bpm"] > 0 ? (double) song["bpm"] : 120.0;
        segments.push_back ({ 0.0, 0.0, firstBpm, beatLength (firstBpm) });

        std::vector<Change> changes;   // and the steps of those that ramp
        const auto addChange = [&changes] (const juce::var& c, bool step)
        {
            const auto beat = (double) c["beat"], bpm = (double) c["bpm"];
            if (std::isfinite (beat) && std::isfinite (bpm) && beat >= 0 && bpm > 0)
                changes.push_back ({ beat, bpm, (bool) c["ramp"], step });
        };
        if (const auto* list = song["tempos"].getArray())
            for (const auto& c : *list)
            {
                addChange (c, false);
                if (const auto* steps = c["steps"].getArray())
                    for (const auto& s : *steps)
                        addChange (s, true);
            }

        std::stable_sort (changes.begin(), changes.end(), [] (auto& a, auto& b) { return a.beat < b.beat; });

        // Meters: the song's own from bar 1, then each change on a bar line of the one before.
        meters.push_back ({ 0.0, 1, perBar });
        if (const auto* list = song["timeSignatures"].getArray())
        {
            std::vector<std::pair<double, int>> found;   // beat, numerator
            for (const auto& m : *list)
            {
                const auto beat = (double) m["beat"];
                const auto numerator = (int) m["numerator"];
                if (std::isfinite (beat) && beat >= 0 && numerator > 0)
                    found.emplace_back (beat, numerator);
            }
            std::stable_sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.first < b.first; });

            for (const auto& [beat, numerator] : found)
            {
                auto& last = meters.back();
                if (beat <= 1.0e-9) { last.numerator = numerator; perBar = numerator; continue; }
                const auto bars = (beat - last.beat) / last.numerator;
                if (bars < 1 - 1.0e-9 || std::abs (bars - std::round (bars)) > 1.0e-6)
                    continue;
                meters.push_back ({ beat, last.bar + (int) std::lround (bars), numerator });
            }
        }

        for (const auto& [beat, bpm, ramp, step] : changes)
        {
            auto& last = segments.back();
            if (beat <= last.beat + 1.0e-9)
            {
                // The first entry (beat 0), or a duplicate: the later one wins, as in the engine.
                last.bpm = bpm;
                last.ramp = ramp;
                last.secondsPerBeat = beatLength (bpm);
                continue;
            }
            segments.push_back ({ beat, last.time + (beat - last.beat) * last.secondsPerBeat, bpm, beatLength (bpm), ramp, step });
        }
    }

    /** Beats in a bar at the start (the song's own time signature). */
    int beatsPerBar() const                 { return perBar; }
    /** True when the time signature changes along the song. */
    bool hasMeterChanges() const            { return meters.size() > 1; }

    /** The bar (1-based) a beat is in. */
    int barAt (double beat) const
    {
        const auto& m = meterAt (std::max (0.0, beat));
        return m.bar + (int) std::floor ((std::max (0.0, beat) - m.beat) / m.numerator + 1.0e-9);
    }

    /** The beat where a bar (1-based) starts. */
    double beatOfBar (int bar) const
    {
        size_t i = 0;
        while (i + 1 < meters.size() && meters[i + 1].bar <= bar)
            ++i;
        return meters[i].beat + (bar - meters[i].bar) * (double) meters[i].numerator;
    }

    /** How many beats the bar holding a beat has. */
    int beatsPerBarAt (double beat) const   { return meterAt (std::max (0.0, beat)).numerator; }
    bool hasChanges() const                 { return segments.size() > 1; }
    double startBpm() const                 { return segments.front().bpm; }

    /** The song beat at a time in seconds (before 0 s: at the first tempo). */
    double beatAt (double seconds) const
    {
        const auto& s = atTime (seconds);
        return s.beat + (seconds - s.time) / s.secondsPerBeat;
    }

    /** Seconds from the song's start at a beat (before beat 0: at the first tempo). */
    double secondsAt (double beat) const
    {
        const auto& s = atBeat (beat);
        return s.time + (beat - s.beat) * s.secondsPerBeat;
    }

    /** How many beats a stretch of the song lasts, from its start and length in seconds. */
    double beatsIn (double startSeconds, double lengthSeconds) const
    {
        return beatAt (startSeconds + lengthSeconds) - beatAt (startSeconds);
    }

    /** How many seconds a stretch of the song lasts, from its start and length in beats. */
    double secondsIn (double startBeat, double lengthBeats) const
    {
        return secondsAt (startBeat + lengthBeats) - secondsAt (startBeat);
    }

    /** How long one beat lasts at a beat. */
    double secondsPerBeatAt (double beat) const     { return atBeat (beat).secondsPerBeat; }

    /** The tempo at a beat. */
    double bpmAt (double beat) const                { return atBeat (beat).bpm; }

    struct Change
    {
        double beat, bpm;
        bool ramp = false;  // glides to the next change
        bool step = false;  // part of a ramp, not a change of its own
    };

    /** The map's changes, first at beat 0 (a ramp's steps aren't changes). */
    std::vector<Change> changes() const
    {
        std::vector<Change> out;
        for (const auto& s : segments)
            if (! s.step)
                out.push_back ({ s.beat, s.bpm, s.ramp });
        return out;
    }

private:
    struct Segment
    {
        double beat, time, bpm, secondsPerBeat;
        bool ramp = false, step = false;
    };

    const Segment& atBeat (double beat) const
    {
        size_t i = 0;
        while (i + 1 < segments.size() && segments[i + 1].beat <= beat + 1.0e-9)
            ++i;
        return segments[i];
    }

    const Segment& atTime (double seconds) const
    {
        size_t i = 0;
        while (i + 1 < segments.size() && segments[i + 1].time <= seconds + 1.0e-9)
            ++i;
        return segments[i];
    }

    struct Meter
    {
        double beat;
        int bar, numerator;
    };

    const Meter& meterAt (double beat) const
    {
        size_t i = 0;
        while (i + 1 < meters.size() && meters[i + 1].beat <= beat + 1.0e-9)
            ++i;
        return meters[i];
    }

    std::vector<Segment> segments;
    std::vector<Meter> meters;
    int perBar = 4;
};

/** Where a clip's content plays: from which of its beats to which, and how far those are moved
    to be beats of the song. One for each repeat of a clip that repeats. */
struct Pass { double from, to, shift; };
inline std::vector<Pass> passesOf (const juce::var& clip, const SongTime& time)
{
    const auto start = time.beatAt ((double) clip["start"]);
    const auto& loop = clip["loop"];
    const auto length = (double) loop["length"];
    if (! loop.isObject() || ! (length > 0.001))
        return { { -1.0e12, 1.0e12, start } };

    std::vector<Pass> passes;
    const auto first = start - (double) loop["phase"];
    const auto end = start + time.beatsIn ((double) clip["start"], (double) clip["length"]);
    for (auto at = first; at < end - 1.0e-6 && passes.size() < 10000; at += length)
    {
        const auto shift = at - (double) loop["start"];
        passes.push_back ({ juce::jmax (at, start) - shift, juce::jmin (at + length, end) - shift, shift });
    }
    return passes;
}

} // namespace label::ai
