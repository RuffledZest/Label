#pragma once

#include <juce_core/juce_core.h>

namespace label::vocal
{

/** A sung note, on the song's timeline in seconds. */
struct VocalNote
{
    double start = 0, end = 0;
    int pitch = 60;            // MIDI note number
    juce::String lyric;
    float velocity = 1.0f;     // 0..~1.3, from the MIDI velocity (100 = 1.0)

    double length() const      { return end - start; }
    bool operator== (const VocalNote&) const = default;
};

/** A phrase: notes sung without a break. Rendered (and cached) as one piece. */
using Phrase = std::vector<VocalNote>;

/** Splits a track's notes into phrases: a rest (lyric "R" or empty) or a gap of
    more than `maxGapSeconds` starts a new phrase. Notes are sorted, and a note that
    overlaps the next one is shortened to end where the next starts (one voice
    sings one note at a time). Rest notes are dropped. */
std::vector<Phrase> splitPhrases (std::vector<VocalNote> notes, double maxGapSeconds = 0.02);

} // namespace label::vocal
