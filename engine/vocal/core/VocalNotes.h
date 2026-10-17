#pragma once

#include <juce_core/juce_core.h>
#include <array>

namespace label::vocal
{

/** How one note is sung, beyond its pitch and lyric. A negative value means
    "automatic": Label picks it from the note's length and the track's expression. */
struct NoteExpression
{
    float vibratoDepth = -1;   // semitones either side of the pitch (0 = no vibrato)
    float vibratoRate = -1;    // wobbles per second
    float vibratoDelay = -1;   // seconds after the note starts before the vibrato begins
    float glide = -1;          // seconds the pitch takes to move into this note from the one before

    bool operator== (const NoteExpression&) const = default;
};

/** A sung note, on the song's timeline in seconds. */
struct VocalNote
{
    double start = 0, end = 0;
    int pitch = 60;            // MIDI note number
    juce::String lyric;
    float velocity = 1.0f;     // 0..~1.3, from the MIDI velocity (100 = 1.0)
    NoteExpression expression;
    int source = -1;           // which note of the track this came from (for reporting back; not part of the sound)
    /** Sing only the consonant of this note's sound: it finishes at the note's start, where its
        vowel would begin, and the rest of the note is the room before the next sound. For an
        English final consonant ("t" of "that") or the first consonant of a cluster ("s" of
        "sweet"), which Japanese would otherwise give a vowel ("to", "su"). */
    bool consonantOnly = false;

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

//==============================================================================
/** The curves drawn in the Vocal Editor. Each is 0 ("as recorded") where nothing is drawn. */
enum class Param
{
    pitch,      // cents added to the automatic pitch line
    volume,     // dB
    gender,     // -1..1: negative = brighter and younger (formants up), positive = deeper (formants down)
    tension,    // -1..1: negative = soft and dark, positive = pressed and bright
    breath,     // -1..1: negative = cleaner, positive = breathier
    count
};

/** A curve: points joined by straight lines, in timeline seconds. Before its first
    point and after its last it is 0. */
struct Curve
{
    std::vector<std::pair<double, float>> points; // sorted by time

    float valueAt (double t) const;
    bool isEmpty() const                { return points.empty(); }

    /** Only the points needed to evaluate it between `from` and `to`. */
    Curve slice (double from, double to) const;

    bool operator== (const Curve&) const = default;
};

/** Everything about a track's singing that isn't in its notes. */
struct Expression
{
    std::array<Curve, (size_t) Param::count> curves;

    /** Auto-pitch strength: how much of Label's automatic pitch expression (glides,
        vibrato, the recording's own wobble) is used. 0 = flat steps, 1 = default, 2 = a lot. */
    float strength = 1.0f;

    const Curve& operator[] (Param p) const { return curves[(size_t) p]; }
    Curve& operator[] (Param p)             { return curves[(size_t) p]; }

    Expression slice (double from, double to) const;
    bool operator== (const Expression&) const = default;
};

} // namespace label::vocal
