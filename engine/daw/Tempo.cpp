#include "daw/Tempo.h"

#include <algorithm>
#include <cmath>

namespace label::tempo
{

namespace
{
    constexpr float jump = 1.0f; // Tracktion's curve for a sudden change (no ramp)

    tracktion::BeatPosition beats (double b)    { return tracktion::BeatPosition::fromBeats (b); }

    juce::String checkBpm (double bpm)
    {
        if (! std::isfinite (bpm) || bpm < minBpm || bpm > maxBpm)
            return "Tempo must be between " + juce::String ((int) minBpm) + " and " + juce::String ((int) maxBpm) + " BPM.";

        return {};
    }
}

std::vector<Change> changesOf (const te::Edit& edit)
{
    std::vector<Change> out;
    auto& sequence = edit.tempoSequence;

    for (int i = 0; i < sequence.getNumTempos(); ++i)
        if (auto* t = sequence.getTempo (i))
            out.push_back ({ t->getStartBeat().inBeats(), t->getBpm() });

    if (out.empty())
        out.push_back ({});

    return out;
}

juce::var describe (const te::Edit& edit)
{
    juce::Array<juce::var> list;
    auto& sequence = edit.tempoSequence;

    for (int i = 0; i < sequence.getNumTempos(); ++i)
    {
        if (auto* t = sequence.getTempo (i))
        {
            juce::DynamicObject::Ptr o = new juce::DynamicObject();
            o->setProperty ("beat", t->getStartBeat().inBeats());
            o->setProperty ("bpm", t->getBpm());
            o->setProperty ("time", t->getStartTime().inSeconds());
            list.add (juce::var (o.get()));
        }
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

    for (int i = sequence.getNumTempos(); --i > 0;)
        sequence.removeTempo (i, false);

    const auto first = changes.empty() ? 120.0 : changes.front().bpm;
    sequence.getTempo (0)->set (beats (0), first, jump, false);

    auto last = 0.0;

    for (size_t i = 1; i < changes.size(); ++i)
    {
        if (changes[i].beat < last + minGapBeats)
            continue;

        sequence.insertTempo (beats (changes[i].beat), changes[i].bpm, jump);
        last = changes[i].beat;
    }
}

juce::String setBpm (te::Edit& edit, int index, double bpm)
{
    if (const auto why = checkBpm (bpm); why.isNotEmpty())
        return why;

    auto* t = edit.tempoSequence.getTempo (index);

    if (t == nullptr || index >= edit.tempoSequence.getNumTempos())
        return "That tempo change no longer exists.";

    t->setBpm (bpm); // keeps what follows on its beats
    return {};
}

juce::String add (te::Edit& edit, double beat, double bpm)
{
    if (const auto why = checkBpm (bpm); why.isNotEmpty())
        return why;

    if (! std::isfinite (beat) || beat < minGapBeats)
        return "A tempo change goes after the start of the song (the first tempo is the song's own).";

    for (const auto& c : changesOf (edit))
        if (std::abs (c.beat - beat) < minGapBeats)
            return "There's already a tempo change there.";

    // Inserted at the tempo already playing there (nothing moves), then changed with the
    // song kept on its beats.
    auto& sequence = edit.tempoSequence;
    const auto playing = sequence.getTempoAt (beats (beat)).getBpm();
    auto setting = sequence.insertTempo (beats (beat), playing, jump);

    if (setting == nullptr)
        return "The tempo change couldn't be added.";

    setting->set (beats (beat), bpm, jump, true);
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
    t->set (beats (beat), t->getBpm(), t->getCurve(), true);
    return {};
}

juce::String remove (te::Edit& edit, int index)
{
    if (index <= 0 || index >= edit.tempoSequence.getNumTempos())
        return index == 0 ? juce::String ("The song's first tempo can't be removed.") : juce::String ("That tempo change no longer exists.");

    edit.tempoSequence.removeTempo (index, true);
    return {};
}

} // namespace label::tempo
