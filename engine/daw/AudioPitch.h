#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <functional>
#include <vector>

/** The pitch of a recording and the notes sung or played in it (time and pitch, step 6:
    docs/plan-time.md): what pitch correction shows and moves.

    Plain terms: WORLD's Harvest (the pitch tracker Label's UTAU singing already uses, built for
    voices) gives the pitch every 5 ms, or none where the sound isn't voiced (a breath, an "s",
    silence). A voiced stretch is then cut into notes where the pitch steps: at each moment the
    median pitch of the 120 ms before it is compared with the 120 ms after it. Vibrato swings to
    both sides of its note within that time, so its medians barely differ; a step to another note
    moves one median a semitone or more from the other. Each note's pitch is the median of its
    middle (its first and last fifths are left out: glides in and out).

    Harvest works on the signal brought down to about 8 kHz; Label low-passes it at 3 kHz first,
    since a voice's harmonics above 4 kHz otherwise fold back as tones that aren't harmonics (at
    A5, 880 Hz, Harvest then found no pitch at all). */
namespace label::audiopitch
{

/** The pitch is read every this many seconds. */
constexpr double framePeriod = 0.005;

/** The range a pitch is looked for in (a bass voice's lowest notes to a soprano's highest). */
constexpr double lowestHz = 60.0, highestHz = 1100.0;

/** A step this large (cents, a semitone is 100) between the medians either side is a new note. */
constexpr double noteStepCents = 70.0;

/** Notes shorter than this (seconds) aren't notes: a short voiced blip between consonants. */
constexpr double shortestNote = 0.06;

/** A pitch Harvest reports counts only where the sound repeats at that pitch's period at least
    this well (normalised correlation, 1 = exactly): Harvest also hears pitches in noise ("s"). */
constexpr double leastPeriodicity = 0.5;

/** No note starts or ends in the first or last this many seconds of a voiced stretch: a scoop
    into a note or a fall off its end belongs to the note. */
constexpr double edgeOfStretch = 0.1;

/** A gap in the voicing shorter than this (seconds) doesn't end a note (the tracker drops a frame
    or two in a soft or rough part of a vowel). */
constexpr double longestDropout = 0.03;

struct Note
{
    /** Seconds from the start of the recording. */
    double start = 0.0, length = 0.0;
    /** As a MIDI note number with a fraction (69 = A 440 Hz; 69.25 is 25 cents sharp of it). */
    double pitch = 0.0;
};

struct Analysis
{
    /** The file was read to its end (worth remembering), even if nothing in it was voiced. */
    bool read = false;
    /** The pitch every framePeriod seconds from the start, in Hz; 0 where it isn't voiced. */
    std::vector<float> hz;
    std::vector<Note> notes;
};

/** A MIDI note number with a fraction for a pitch in Hz. */
double midiOf (double hz);

/** The pitch every framePeriod seconds of a mono signal (Hz, 0 where not voiced). `stop`,
    checked between parts, ends it early (then the result is empty). */
std::vector<float> track (const float* mono, juce::int64 numSamples, double sampleRate, const std::function<bool()>& stop = {});

/** The notes in a pitch curve made by `track`. */
std::vector<Note> notesOf (const std::vector<float>& hz);

/** The pitch and notes of a file (its first two channels mixed to one). Slow (a few seconds a
    minute of audio); safe on any thread (its own reader; `formats` must outlive the call). */
Analysis listen (const juce::File&, juce::AudioFormatManager& formats, const std::function<bool()>& stop = {});

} // namespace label::audiopitch
