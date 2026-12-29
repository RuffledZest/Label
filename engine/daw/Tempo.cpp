#include "daw/Tempo.h"
#include "daw/SongEnd.h"

#include <algorithm>
#include <cmath>

namespace label::tempo
{

namespace
{
    constexpr float jump = 1.0f;     // Tracktion's curve for a sudden change
    constexpr float straight = 0.0f; // ... and for a straight line to the next tempo

    float curveOf (bool ramp)                   { return ramp ? straight : jump; }
    bool isRamp (const te::TempoSetting& t)     { return std::abs (t.getCurve()) < 1.0f; }

    tracktion::BeatPosition beats (double b)    { return tracktion::BeatPosition::fromBeats (b); }

    juce::String checkBpm (double bpm)
    {
        if (! std::isfinite (bpm) || bpm < minBpm || bpm > maxBpm)
            return "Tempo must be between " + juce::String ((int) minBpm) + " and " + juce::String ((int) maxBpm) + " BPM.";

        return {};
    }

    /** Keeps the loop range and a placed end marker on their beats through a change of tempo, as the clips
        are (they are stored in seconds). In the same undo step. */
    struct KeepsBeats
    {
        explicit KeepsBeats (te::Edit& e) : edit (e)
        {
            const auto beatOf = [this] (double seconds) { return edit.tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (seconds)); };

            if (const auto range = songend::rangeOf (edit))
                rangeBeats = { beatOf (range->getStart()), beatOf (range->getEnd()) };
            if (const auto end = songend::manualEnd (edit))
                endBeat = beatOf (*end);
        }

        ~KeepsBeats()
        {
            const auto timeOf = [this] (tracktion::BeatPosition beat) { return edit.tempoSequence.toTime (beat).inSeconds(); };
            const auto moved = [] (double from, double to) { return std::abs (from - to) > 1.0e-6; };
            auto* um = &edit.getUndoManager();

            if (rangeBeats.has_value())
            {
                const auto was = songend::rangeOf (edit);
                const auto start = timeOf (rangeBeats->first), end = std::max (start + songend::minimumRange + 1.0e-6, timeOf (rangeBeats->second));
                if (! was.has_value() || moved (was->getStart(), start) || moved (was->getEnd(), end))
                    songend::setRange (edit, juce::Range<double> (start, end), um);
            }
            if (endBeat.has_value())
                if (const auto end = timeOf (*endBeat); moved (songend::manualEnd (edit).value_or (0.0), end))
                    songend::setManualEnd (edit, end, um);

            songend::sync (edit);
        }

        te::Edit& edit;
        std::optional<std::pair<tracktion::BeatPosition, tracktion::BeatPosition>> rangeBeats;
        std::optional<tracktion::BeatPosition> endBeat;
    };
}

std::vector<Change> changesOf (const te::Edit& edit)
{
    std::vector<Change> out;
    auto& sequence = edit.tempoSequence;

    for (int i = 0; i < sequence.getNumTempos(); ++i)
        if (auto* t = sequence.getTempo (i))
            out.push_back ({ t->getStartBeat().inBeats(), t->getBpm(), i + 1 < sequence.getNumTempos() && isRamp (*t) });

    if (out.empty())
        out.push_back ({});

    return out;
}

double bpmAt (const std::vector<Change>& changes, double beat)
{
    if (changes.empty())
        return 120.0;

    size_t i = 0;
    while (i + 1 < changes.size() && changes[i + 1].beat <= beat + 1.0e-6)
        ++i;

    const auto& c = changes[i];
    if (! c.ramp || i + 1 >= changes.size())
        return c.bpm;

    const auto& next = changes[i + 1];
    return c.bpm + (next.bpm - c.bpm) * juce::jlimit (0.0, 1.0, (beat - c.beat) / (next.beat - c.beat));
}

std::vector<Step> stepsOf (const te::Edit& edit)
{
    std::vector<Step> out;
    const auto changes = changesOf (edit);
    auto position = te::createPosition (edit.tempoSequence);

    for (size_t i = 0; i < changes.size(); ++i)
    {
        const auto& c = changes[i];
        out.push_back ({ c.beat, c.bpm, edit.tempoSequence.toTime (beats (c.beat)).inSeconds() });

        if (! c.ramp)
            continue;

        const auto end = changes[i + 1].beat;
        position.set (beats (c.beat + 1.0e-6)); // just inside the first step

        while (position.next() && position.getBeats().inBeats() < end - 1.0e-6)
            out.push_back ({ position.getBeats().inBeats(), position.getTempo(), position.getTime().inSeconds() });
    }

    return out;
}

juce::var describe (const te::Edit& edit)
{
    juce::Array<juce::var> list;
    const auto steps = stepsOf (edit);
    size_t at = 0;

    const auto describeStep = [] (const Step& s)
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("beat", s.beat);
        o->setProperty ("bpm", s.bpm);
        o->setProperty ("time", s.time);
        return o;
    };

    const auto changes = changesOf (edit);
    for (size_t i = 0; i < changes.size(); ++i)
    {
        auto o = describeStep (steps[at++]);

        if (changes[i].ramp)
        {
            juce::Array<juce::var> rest;
            while (at < steps.size() && steps[at].beat < changes[i + 1].beat - 1.0e-6)
                rest.add (juce::var (describeStep (steps[at++]).get()));

            o->setProperty ("ramp", true);
            o->setProperty ("steps", rest);
        }

        list.add (juce::var (o.get()));
    }

    return list;
}

void setChanges (te::Edit& edit, std::vector<Change> changes)
{
    auto& sequence = edit.tempoSequence;

    changes.erase (std::remove_if (changes.begin(), changes.end(), [] (const Change& c)
                                   { return ! std::isfinite (c.beat) || c.beat < 0 || checkBpm (c.bpm).isNotEmpty(); }),
                   changes.end());
    std::stable_sort (changes.begin(), changes.end(), [] (const Change& a, const Change& b) { return a.beat < b.beat; });

    std::vector<Change> kept { changes.empty() ? Change() : changes.front() };
    kept.front().beat = 0;

    for (size_t i = 1; i < changes.size(); ++i)
        if (changes[i].beat >= kept.back().beat + minGapBeats)
            kept.push_back (changes[i]);

    kept.back().ramp = false; // nothing to glide to

    for (int i = sequence.getNumTempos(); --i > 0;)
        sequence.removeTempo (i, false);

    sequence.getTempo (0)->set (beats (0), kept.front().bpm, curveOf (kept.front().ramp), false);

    for (size_t i = 1; i < kept.size(); ++i)
        sequence.insertTempo (beats (kept[i].beat), kept[i].bpm, curveOf (kept[i].ramp));
}

juce::String setBpm (te::Edit& edit, int index, double bpm)
{
    if (const auto why = checkBpm (bpm); why.isNotEmpty())
        return why;

    auto* t = edit.tempoSequence.getTempo (index);

    if (t == nullptr || index >= edit.tempoSequence.getNumTempos())
        return "That tempo change no longer exists.";

    const KeepsBeats keep (edit);
    t->setBpm (bpm); // keeps what follows on its beats
    return {};
}

juce::String add (te::Edit& edit, double beat, double bpm)
{
    if (const auto why = checkBpm (bpm); why.isNotEmpty())
        return why;

    if (! std::isfinite (beat) || beat < minGapBeats)
        return "A tempo change goes after the start of the song (the first tempo is the song's own).";

    // Added inside a ramp, it carries the ramp on to the next change.
    bool ramp = false;

    for (const auto& c : changesOf (edit))
    {
        if (std::abs (c.beat - beat) < minGapBeats)
            return "There's already a tempo change there.";

        if (c.beat < beat)
            ramp = c.ramp;
    }

    const KeepsBeats keep (edit);
    te::EditTimecodeRemapperSnapshot snap; // the song is kept on its beats
    snap.savePreChangeState (edit);

    if (edit.tempoSequence.insertTempo (beats (beat), bpm, curveOf (ramp)) == nullptr)
        return "The tempo change couldn't be added.";

    snap.remapEdit (edit);
    return {};
}

juce::String move (te::Edit& edit, int index, double beat)
{
    const auto changes = changesOf (edit);

    if (index <= 0 || index >= (int) changes.size())
        return index == 0 ? juce::String ("The song's first tempo stays at the start.") : juce::String ("That tempo change no longer exists.");

    const auto before = changes[(size_t) index - 1].beat;
    const auto after = (size_t) index + 1 < changes.size() ? changes[(size_t) index + 1].beat : std::numeric_limits<double>::infinity();

    if (! std::isfinite (beat) || beat < before + minGapBeats || beat > after - minGapBeats)
        return "A tempo change stays between the ones before and after it.";

    auto* t = edit.tempoSequence.getTempo (index);
    const KeepsBeats keep (edit);
    t->set (beats (beat), t->getBpm(), t->getCurve(), true);
    return {};
}

juce::String remove (te::Edit& edit, int index)
{
    if (index <= 0 || index >= edit.tempoSequence.getNumTempos())
        return index == 0 ? juce::String ("The song's first tempo can't be removed.") : juce::String ("That tempo change no longer exists.");

    const KeepsBeats keep (edit);
    te::EditTimecodeRemapperSnapshot snap;
    snap.savePreChangeState (edit);

    // The last one gone, a ramp to it has nothing to glide to: the tempo before it carries on.
    if (index == edit.tempoSequence.getNumTempos() - 1)
        if (auto* before = edit.tempoSequence.getTempo (index - 1))
            before->set (before->getStartBeat(), before->getBpm(), jump, false);

    edit.tempoSequence.removeTempo (index, false);
    snap.remapEdit (edit);
    return {};
}

juce::String setRamp (te::Edit& edit, int index, bool ramp)
{
    const auto count = edit.tempoSequence.getNumTempos();

    if (index < 0 || index >= count)
        return "That tempo change no longer exists.";

    if (ramp && index == count - 1)
        return "There's no tempo change after this one to glide to. Add one first.";

    auto* t = edit.tempoSequence.getTempo (index);
    const KeepsBeats keep (edit);
    t->set (t->getStartBeat(), t->getBpm(), curveOf (ramp), true);
    return {};
}

//==============================================================================
// Meters. Every edit is made in bar numbers (where a change sits on the ruler) and turned back
// into beats: with one beat length for the whole song, a bar is `numerator` beats.
namespace
{
    struct BarMeter
    {
        int bar = 1;            // 1-based
        int numerator = 4;
    };

    std::vector<BarMeter> inBars (const std::vector<Meter>& meters)
    {
        std::vector<BarMeter> out;
        double bar = 1;

        for (size_t i = 0; i < meters.size(); ++i)
        {
            if (i > 0)
                bar += (meters[i].beat - meters[i - 1].beat) / juce::jmax (1, meters[i - 1].numerator);

            out.push_back ({ (int) std::llround (bar), meters[i].numerator });
        }

        return out;
    }

    std::vector<Meter> inBeats (const std::vector<BarMeter>& bars)
    {
        std::vector<Meter> out;

        for (size_t i = 0; i < bars.size(); ++i)
        {
            const auto beat = i == 0 ? 0.0 : out.back().beat + (bars[i].bar - bars[i - 1].bar) * (double) bars[i - 1].numerator;
            out.push_back ({ beat, bars[i].numerator });
        }

        return out;
    }

    juce::String checkNumerator (int numerator)
    {
        if (numerator < 1 || numerator > maxNumerator)
            return "A bar has from 1 to " + juce::String (maxNumerator) + " beats.";

        return {};
    }

    /** Makes Tracktion's time signatures exactly `meters` (sorted, first at beat 0). */
    void apply (te::Edit& edit, const std::vector<Meter>& meters, int denominator)
    {
        auto& sequence = edit.tempoSequence;

        for (int i = sequence.getNumTimeSigs(); --i > 0;)
            sequence.removeTimeSig (i);

        auto* first = sequence.getTimeSig (0);
        first->numerator = meters.front().numerator;
        first->denominator = denominator;

        for (size_t i = 1; i < meters.size(); ++i)
        {
            if (auto ts = sequence.insertTimeSig (beats (meters[i].beat)))
            {
                ts->startBeatNumber = beats (meters[i].beat);
                ts->numerator = meters[i].numerator;
                ts->denominator = denominator;
            }
        }
    }

    /** Applies an edit made in bars: sorted, first at bar 1, no two at one bar. */
    juce::String applyBars (te::Edit& edit, std::vector<BarMeter> bars, int denominator)
    {
        std::stable_sort (bars.begin(), bars.end(), [] (const BarMeter& a, const BarMeter& b) { return a.bar < b.bar; });

        if (bars.empty() || bars.front().bar != 1)
            return "The song's own time signature stays at the start.";

        for (size_t i = 1; i < bars.size(); ++i)
            if (bars[i].bar == bars[i - 1].bar)
                return "There's already a time signature change at bar " + juce::String (bars[i].bar) + ".";

        apply (edit, inBeats (bars), denominator);
        return {};
    }
}

bool isDenominator (int d)
{
    return d == 2 || d == 4 || d == 8 || d == 16;
}

std::vector<Meter> metersOf (const te::Edit& edit)
{
    std::vector<Meter> out;
    auto& sequence = edit.tempoSequence;

    for (int i = 0; i < sequence.getNumTimeSigs(); ++i)
        if (auto* ts = sequence.getTimeSig (i))
            out.push_back ({ i == 0 ? 0.0 : ts->getStartBeat().inBeats(), ts->numerator.get() });

    if (out.empty())
        out.push_back ({});

    std::stable_sort (out.begin(), out.end(), [] (const Meter& a, const Meter& b) { return a.beat < b.beat; });
    return out;
}

int denominatorOf (const te::Edit& edit)
{
    if (auto* ts = edit.tempoSequence.getTimeSig (0))
        return ts->denominator.get();

    return 4;
}

juce::var describeMeters (const te::Edit& edit)
{
    const auto meters = metersOf (edit);
    const auto bars = inBars (meters);
    const auto denominator = denominatorOf (edit);
    juce::Array<juce::var> list;

    for (size_t i = 0; i < meters.size(); ++i)
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("beat", meters[i].beat);
        o->setProperty ("numerator", meters[i].numerator);
        o->setProperty ("denominator", denominator);
        o->setProperty ("time", edit.tempoSequence.toTime (beats (meters[i].beat)).inSeconds());
        o->setProperty ("bar", bars[i].bar);
        list.add (juce::var (o.get()));
    }

    return list;
}

double beatOfBar (const te::Edit& edit, int bar)
{
    const auto meters = metersOf (edit);
    const auto bars = inBars (meters);
    size_t i = 0;

    while (i + 1 < bars.size() && bars[i + 1].bar <= bar)
        ++i;

    return meters[i].beat + (bar - bars[i].bar) * (double) meters[i].numerator;
}

int barAt (const te::Edit& edit, double beat)
{
    const auto meters = metersOf (edit);
    const auto bars = inBars (meters);
    beat = std::max (0.0, beat);
    size_t i = 0;

    while (i + 1 < meters.size() && meters[i + 1].beat <= beat + 1.0e-9)
        ++i;

    return bars[i].bar + (int) std::floor ((beat - meters[i].beat) / meters[i].numerator + 1.0e-9);
}

void setMeters (te::Edit& edit, std::vector<Meter> meters, int denominator)
{
    if (! isDenominator (denominator))
        denominator = 4;

    meters.erase (std::remove_if (meters.begin(), meters.end(), [] (const Meter& m)
                                  { return ! std::isfinite (m.beat) || m.beat < 0 || checkNumerator (m.numerator).isNotEmpty(); }),
                  meters.end());
    std::stable_sort (meters.begin(), meters.end(), [] (const Meter& a, const Meter& b) { return a.beat < b.beat; });

    if (meters.empty())
        meters.push_back ({});

    meters.front().beat = 0;

    // Each change on a bar line of the one before it (whole bars between them).
    std::vector<Meter> kept { meters.front() };

    for (size_t i = 1; i < meters.size(); ++i)
    {
        const auto bars = (meters[i].beat - kept.back().beat) / kept.back().numerator;

        if (bars >= 1 - 1e-9 && std::abs (bars - std::round (bars)) < 1e-6)
            kept.push_back ({ kept.back().beat + std::round (bars) * kept.back().numerator, meters[i].numerator });
    }

    apply (edit, kept, denominator);
}

juce::String setMeter (te::Edit& edit, int index, int numerator, int denominator)
{
    if (const auto why = checkNumerator (numerator); why.isNotEmpty())
        return why;

    auto bars = inBars (metersOf (edit));

    if (index < 0 || index >= (int) bars.size())
        return "That time signature change no longer exists.";

    const auto song = denominatorOf (edit);

    if (index == 0 && ! isDenominator (denominator))
        return "The beat is a half, quarter, eighth or sixteenth note (2, 4, 8 or 16).";

    if (index > 0 && denominator != song)
        return "A change keeps the song's beat (the bottom number, " + juce::String (song)
             + "). Change the song's own time signature to change it everywhere.";

    bars[(size_t) index].numerator = numerator;
    return applyBars (edit, std::move (bars), index == 0 ? denominator : song);
}

juce::String addMeter (te::Edit& edit, int bar, int numerator)
{
    if (const auto why = checkNumerator (numerator); why.isNotEmpty())
        return why;

    if (bar < 2 || bar > 100000)
        return "A time signature change goes at bar 2 or later (bar 1 is the song's own).";

    auto bars = inBars (metersOf (edit));
    bars.push_back ({ bar, numerator });
    return applyBars (edit, std::move (bars), denominatorOf (edit));
}

juce::String moveMeter (te::Edit& edit, int index, int bar)
{
    auto bars = inBars (metersOf (edit));

    if (index == 0)
        return "The song's own time signature stays at the start.";

    if (index < 0 || index >= (int) bars.size())
        return "That time signature change no longer exists.";

    if (bar < 2 || bar > 100000)
        return "A time signature change goes at bar 2 or later (bar 1 is the song's own).";

    bars[(size_t) index].bar = bar;
    return applyBars (edit, std::move (bars), denominatorOf (edit));
}

juce::String removeMeter (te::Edit& edit, int index)
{
    auto bars = inBars (metersOf (edit));

    if (index == 0)
        return "The song's own time signature can't be removed.";

    if (index < 0 || index >= (int) bars.size())
        return "That time signature change no longer exists.";

    bars.erase (bars.begin() + index);
    return applyBars (edit, std::move (bars), denominatorOf (edit));
}

} // namespace label::tempo
