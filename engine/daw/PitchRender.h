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

/** Seconds of the recording from `start` to `end` sound `semitones` higher (lower if negative).
    `drift` (0 to 1) flattens the pitch's slow wander in that stretch by that much (see driftFix). */
struct Shift
{
    double start = 0.0, end = 0.0, semitones = 0.0;
    double drift = 0.0;
};

/** A shift fades in and out over this long (seconds), centred on its start and end; two shifts
    that meet glide from one to the other over it. */
constexpr double rampSeconds = 0.02;

/** The shift (semitones) the recording has at `seconds` (without flattening: see fixAt). */
double shiftAt (const std::vector<Shift>&, double seconds);

/** Drift is the pitch averaged over this long (seconds, twice over: a triangle twice as wide).
    Its first average has no 5 Hz in it at all, so vibrato (5-7 Hz) is left as sung while a slow
    wander (under 1-2 Hz) is flattened. */
constexpr double driftWindow = 0.2;

/** Only pitch within this far (semitones) of a stretch's centre counts as its drift: a tracker's
    octave slip, or a scoop into the note, is left out of the average (so the fix is never more
    than this either). */
constexpr double driftReach = 1.0;

/** Whether any shift flattens drift (the render then needs the recording's pitch). */
bool flattens (const std::vector<Shift>&);

/** Plain terms: what flattening adds (semitones) at each frame of `hz`, the recording's pitch
    curve (daw/AudioPitch: Hz every framePeriod, 0 where not voiced). In each shift with some
    drift, the pitch averaged over driftWindow (its voiced frames within driftReach of the centre)
    is pulled toward the stretch's centre (the median of its middle, as a note's pitch) by `drift`,
    fading in and out over rampSeconds as a shift does (the stretch's edge values held through the
    ramps outside it). 0 everywhere else. */
std::vector<float> driftFix (const std::vector<Shift>&, const std::vector<float>& hz);

/** The fix at `seconds`, between frames in a straight line (0 past either end). */
double fixAt (const std::vector<float>& fix, double seconds);

/** The recording with its shifts, and `fix` (from driftFix) added: the same channels and length.
    With nothing to move, a plain copy. `stop`, checked between blocks, ends it early (then the
    result is empty). */
juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& recording, double sampleRate, const std::vector<Shift>&,
                                 const std::function<bool()>& stop = {}, const std::vector<float>& fix = {});

/** Fills `into` (its channels, `count` samples from its start) with the recording from `start`;
    false if it can't be read. Never asked for samples past the recording's end. */
using Reader = std::function<bool (juce::int64 start, int count, juce::AudioBuffer<float>& into)>;
/** Takes the next `count` samples of the result from `from` (in order); false if they can't be kept. */
using Writer = std::function<bool (const juce::AudioBuffer<float>& from, int count)>;

/** As render, a part at a time, so a long recording needn't be in memory: reads the recording
    through `read` and hands the result to `write` in order. False if stopped, or if reading or
    writing failed. */
bool render (const Reader& read, juce::int64 length, int channels, double sampleRate, const std::vector<Shift>&,
             const Writer& write, const std::function<bool()>& stop = {}, const std::vector<float>& fix = {});

} // namespace label::pitchrender
