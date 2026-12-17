#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <optional>

/** Detecting an audio file's tempo (time and pitch, step 4: docs/plan-time.md).

    Plain terms: Tracktion's TempoDetect (SoundTouch's BPMDetect) listens to the whole file and
    guesses its beats per minute. Reading a long file takes a moment, so Session runs it on a
    background thread. A guess can be off by a factor of two (it hears eighth notes as the beat,
    or every other beat); `foldIntoRange` brings it into the range most music is counted in. */
namespace label::tempodetect
{

namespace te = tracktion::engine;

/** The range a detected tempo is folded into (doubled or halved until inside). */
constexpr double lowestBpm = 70.0, highestBpm = 180.0;

/** Below this sample rate there's no detecting (SoundTouch's BPMDetect counts in 1 kHz steps and
    overruns its buffer under about 8 kHz): such files (phone recordings) have no tempo. */
constexpr double lowestSampleRate = 9000.0;

struct Result
{
    /** The file was read to its end (worth remembering), even if no beat was found. */
    bool read = false;
    /** Folded into range and rounded to a hundredth (a whole number when within 0.1 of one);
        nothing when there's no steady beat. */
    std::optional<double> bpm;
};

/** Listens to the whole file for its tempo. Slow; safe on any thread (its own reader; `formats`
    must outlive the call). `stop`, checked between blocks, ends it early (then `read` is false). */
Result listen (const juce::File&, juce::AudioFormatManager& formats, const std::function<bool()>& stop = {});

/** The tempo `listen` finds, if any. */
inline std::optional<double> detect (const juce::File& file, juce::AudioFormatManager& formats)
{
    return listen (file, formats).bpm;
}

/** Doubles or halves `bpm` until it lies in [lowestBpm, highestBpm). */
double foldIntoRange (double bpm);

/** What identifies a file's contents for a cache of detected tempos: its path, size and time
    (a file replaced by one of the same size that keeps the old time isn't noticed). */
juce::String cacheKey (const juce::File&);

} // namespace label::tempodetect
