#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <functional>
#include <vector>

/** Rendering a recording with some of its notes moved in pitch (time and pitch, step 6, part 3:
    docs/plan-time.md). Pitch correction plays this corrected copy in place of the file.

    Plain terms: the recording goes through Signalsmith Stretch (the stretcher Label already uses
    for clip pitch and speed) at its own speed, so the copy is exactly as long as the original and
    every moment stays where it was; only the pitch moves, and only where a shift says. The
    stretcher's formant correction keeps a voice's vowels where they were, so a voice moved up
    doesn't turn small and squeaky. Between a shifted stretch and what's around it the pitch
    glides over `rampSeconds`. */
namespace label::pitchrender
{

/** Seconds of the recording from `start` to `end` sound `semitones` higher (lower if negative). */
struct Shift
{
    double start = 0.0, end = 0.0, semitones = 0.0;
};

/** A shift fades in and out over this long (seconds), centred on its start and end; two shifts
    that meet glide from one to the other over it. */
constexpr double rampSeconds = 0.02;

/** The shift (semitones) the recording has at `seconds`. */
double shiftAt (const std::vector<Shift>&, double seconds);

/** The recording with its shifts: the same channels and length. With no shifts (or only shifts
    of 0), a plain copy. `stop`, checked between blocks, ends it early (then the result is empty). */
juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& recording, double sampleRate, const std::vector<Shift>&,
                                 const std::function<bool()>& stop = {});

} // namespace label::pitchrender
