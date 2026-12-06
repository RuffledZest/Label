#pragma once

#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace label::vocal
{

/** A song's tempo: where it changes, in beats (quarter notes, the hosts' "ppq") from the song's
    start, and the tempo from each change on. Converts beats to seconds and back.

    Why the Label Vocal plugin needs its own (M7 step 3): plugin formats (VST3, CLAP) tell a plugin
    only the tempo at the start of each block, never the whole map. A singing plugin renders whole
    phrases ahead of time, in seconds, so it keeps the map it has heard so far (setFrom) and places
    its notes with it. Label's own vocal tracks don't need this: they ask Tracktion's tempo sequence.

    Tempo is constant between changes (a ramp in the host is heard as many small steps). The first
    change is always at beat 0. A value type; not thread-safe to change while read. */
class TempoMap
{
public:
    struct Change
    {
        double beat = 0, bpm = 120;
        bool operator== (const Change&) const = default;
    };

    /** The most changes kept. A host ramping its tempo for minutes gives one per block; past this
        the map stops learning (it keeps what it has). */
    static constexpr size_t maxChanges = 1 << 16;

    /** Two tempos closer than this are the same (hosts round their tempo differently per block). */
    static constexpr double bpmTolerance = 1.0e-3;

    TempoMap() : TempoMap (120.0) {}

    /** One tempo for the whole song. */
    explicit TempoMap (double bpm)
    {
        changes.push_back ({ 0.0, isTempo (bpm) ? bpm : 120.0 });
        update();
    }

    /** From a list of changes, leniently: invalid ones are skipped, the rest sorted; the first
        change is moved to beat 0. Changes that keep the same tempo are merged. */
    static TempoMap fromChanges (std::vector<Change> list)
    {
        list.erase (std::remove_if (list.begin(), list.end(), [] (const Change& c)
                    { return ! std::isfinite (c.beat) || ! isTempo (c.bpm); }), list.end());
        std::stable_sort (list.begin(), list.end(), [] (const Change& a, const Change& b) { return a.beat < b.beat; });

        TempoMap map (list.empty() ? 120.0 : list.front().bpm);

        for (size_t i = 1; i < list.size() && map.changes.size() < maxChanges; ++i)
            map.setFrom (list[i].beat, list[i].bpm);

        return map;
    }

    const std::vector<Change>& getChanges() const   { return changes; }
    bool isConstant() const                         { return changes.size() == 1; }

    double bpmAt (double beat) const                { return changes[indexAt (beat)].bpm; }

    /** Seconds from the song's start. Before beat 0 the first tempo carries on backwards. */
    double secondsAt (double beat) const
    {
        const auto i = indexAt (beat);
        return seconds[i] + (beat - changes[i].beat) * 60.0 / changes[i].bpm;
    }

    double beatAt (double time) const
    {
        // The last change at or before `time`.
        const auto it = std::upper_bound (seconds.begin(), seconds.end(), time);
        const auto i = it == seconds.begin() ? (size_t) 0 : (size_t) (it - seconds.begin()) - 1;
        return changes[i].beat + (time - seconds[i]) * changes[i].bpm / 60.0;
    }

    /** True if the map already has `bpm` at `beat`. */
    bool agrees (double beat, double bpm) const     { return std::abs (bpmAt (beat) - bpm) <= bpmTolerance; }

    /** The host plays at `bpm` from `beat` on. Changes the map knew from there on are dropped:
        they may be stale (the user edited the host's tempo) and are heard again when played.
        Returns whether the map changed. */
    bool setFrom (double beat, double bpm)
    {
        if (! std::isfinite (beat) || ! isTempo (bpm))
            return false;

        if (beat <= 0.0)
        {
            if (changes.size() == 1 && std::abs (changes[0].bpm - bpm) <= bpmTolerance)
                return false;

            changes.assign (1, { 0.0, bpm });
            update();
            return true;
        }

        const auto before = changes;

        // Everything at or after `beat` goes (the first change, at 0, stays: beat > 0 here).
        changes.erase (std::lower_bound (changes.begin() + 1, changes.end(), beat,
                                         [] (const Change& c, double b) { return c.beat < b; }),
                       changes.end());

        if (std::abs (changes.back().bpm - bpm) > bpmTolerance && changes.size() < maxChanges)
            changes.push_back ({ beat, bpm });

        if (changes == before)
            return false;

        update();
        return true;
    }

    /** Where a tempo change the host made between two of its blocks most likely is: the coarsest
        beat division (whole beat, half, quarter... down to a 64th) in (after, upTo], since songs
        change tempo on the beat; `upTo` (the block where it was heard) if there's none. */
    static double likelyChangeBeat (double after, double upTo)
    {
        if (! (upTo > after))
            return upTo;

        for (double step = 1.0; step >= 1.0 / 64.0; step *= 0.5)
        {
            const auto onGrid = std::floor (upTo / step) * step;
            if (onGrid > after)
                return onGrid;
        }

        return upTo;
    }

    bool operator== (const TempoMap& other) const   { return changes == other.changes; }

private:
    static bool isTempo (double bpm)                { return std::isfinite (bpm) && bpm >= 1.0 && bpm <= 10000.0; }

    size_t indexAt (double beat) const
    {
        const auto it = std::upper_bound (changes.begin(), changes.end(), beat,
                                          [] (double b, const Change& c) { return b < c.beat; });
        return it == changes.begin() ? (size_t) 0 : (size_t) (it - changes.begin()) - 1;
    }

    void update()
    {
        seconds.resize (changes.size());
        seconds[0] = 0.0;

        for (size_t i = 1; i < changes.size(); ++i)
            seconds[i] = seconds[i - 1] + (changes[i].beat - changes[i - 1].beat) * 60.0 / changes[i - 1].bpm;
    }

    std::vector<Change> changes;    // sorted by beat, the first at 0, never empty
    std::vector<double> seconds;    // the time of each change
};

} // namespace label::vocal
