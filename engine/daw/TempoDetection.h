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

/** The file's tempo, folded into range and rounded to a hundredth (a whole number when within
    0.1 of one), or nothing when the file can't be read or has no steady beat. Slow: reads the
    whole file. Safe on any thread (its own reader; `formats` must outlive the call). */
std::optional<double> detect (const juce::File&, juce::AudioFormatManager& formats);

/** Doubles or halves `bpm` until it lies in [lowestBpm, highestBpm). */
double foldIntoRange (double bpm);

/** What identifies a file's contents for a cache of detected tempos: its path, size and time. */
juce::String cacheKey (const juce::File&);

} // namespace label::tempodetect
