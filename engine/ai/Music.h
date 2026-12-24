#pragma once

#include <juce_core/juce_core.h>

#include <vector>

/** Music theory for the AI's tools (docs/plan-ai.md, the music harness): Label does the maths,
    so the AI asks for "up a third, in key" or "quantize to 16ths, 70%" and gets it exactly,
    whatever model the user brings.

    Notes here are plain values: pitch (MIDI), start and length in beats, velocity. */
namespace label::ai::music
{

struct Note
{
    int pitch = 60;
    double start = 0, length = 1;
    int velocity = 100;
};

/** "C4" for 60 (middle C is C4). */
juce::String noteName (int pitch);

struct Key
{
    int tonic = 0;          // pitch class, 0 = C
    bool minor = false;
    // Empty: the major or natural minor scale (by `minor`). Else one of a song key's other scales
    // (daw/SongKey): "harmonic minor", "major pentatonic" or "minor pentatonic".
    juce::String kind;
    double confidence = 0;  // 0..1: how much better it fits than the next best key

    juce::String name() const;              // "A minor", "Eb major", "A minor pentatonic"
    bool contains (int pitch) const;         // the pitch is in its scale (natural minor unless `kind`)
    std::vector<int> scale() const;          // its pitch classes (7, or 5 for a pentatonic), from the tonic
};

/** The key the notes are most likely in (Krumhansl–Schmuckler: the pitch classes, weighted by
    how long they sound, against each of the 24 major and minor key profiles). confidence 0 when
    there are no notes. */
Key detectKey (const std::vector<Note>&);

/** A song's chosen key (the song state's "key": daw/SongKey) by name: "A minor", "Eb harmonic
    minor" (a root 0-11 and the scale's name). */
juce::String songKeyName (int root, const juce::String& scale);

/** Parses "C major", "a minor", "F# minor", "Bb major", "Eb", and a song key's other scales
    ("D harmonic minor", "G major pentatonic", "A minor pentatonic": songKeyName's names).
    Returns false if it can't. */
bool parseKey (const juce::String&, Key&);

/** The nearest pitch in the key's scale (ties go down). */
int snapToScale (int pitch, const Key&);

/** Moves a pitch by scale steps (2 = up a third), keeping it in the key; a pitch outside the scale
    is snapped first. */
int moveByScaleSteps (int pitch, int steps, const Key&);

/** The start moved toward the nearest grid line: strength 1 lands on it, 0.5 halfway. With
    swing (0..1), every second grid line is later by up to a third of a step (1: triplet feel,
    2:1), as the piano roll's Quantize (ui/src/pianoroll/noteEdits.ts swungGridLine). The lines are
    counted from `barStart` (the start of the note's bar), so no bar's first note is late. */
double quantize (double start, double grid, double strength, double swing = 0, double barStart = 0);

/** The chord the notes sounding in [from, to) beats most look like: "Am", "F", "G7", "Cmaj7",
    "Bdim", "Esus4"; "" when nothing sounds. Weighted by how long each pitch class sounds. */
juce::String chordIn (const std::vector<Note>&, double from, double to);

} // namespace label::ai::music
