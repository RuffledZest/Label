#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <optional>

/** Stretch and pitch per audio clip (time and pitch, step 3: docs/plan-time.md).

    Plain terms: an audio clip can play its file faster or slower without changing its pitch
    (its speed: 0.5 plays it at half speed, so it lasts twice as long), and higher or lower
    without changing its length (its pitch, in semitones; cents are hundredths of one). Both
    play a copy of the file made in the background by the time-stretcher (Signalsmith Stretch),
    as clips that follow the song's tempo do. Its quality is "best" (Signalsmith's default) or
    "faster" (its cheaper preset, for many stretched clips on a slow computer).

    A clip that follows the song's tempo (daw/ClipTempo) gets its speed from the tempo; stretching
    it changes its own tempo instead (the tempo its file is taken to have been played at). */
namespace label::clipstretch
{

namespace te = tracktion::engine;

/** The range of a clip's own speed, and of its pitch in semitones either way. */
constexpr double minSpeed = 0.25, maxSpeed = 4.0, maxSemitones = 24.0;

enum class Quality { best, faster };

/** The clip's own speed: seconds of its file per second on the timeline. 1 for a clip that
    follows the tempo (its speed comes from the tempo: cliptempo::speedOf). */
double speedOf (const te::WaveAudioClip&);

/** The clip's pitch change in semitones (fractions are cents). */
double pitchOf (const te::WaveAudioClip&);

Quality qualityOf (const te::WaveAudioClip&);
juce::String nameOf (Quality);
std::optional<Quality> qualityNamed (const juce::String&);

/** Plays the clip at `speed`, from where it starts: the same part of its file, so its length
    and offset scale by the old speed over the new one. Refused for a clip that follows the
    song's tempo (use its own tempo). Returns an error message, or empty. */
juce::String setSpeed (te::WaveAudioClip&, double speed);

/** Stretches the part of its file the clip plays now over `range` on the timeline (dragging an
    edge with Ctrl). A clip that follows the tempo gets the own tempo that gives that length.
    Returns an error message, or empty. */
juce::String stretchTo (te::WaveAudioClip&, tracktion::TimeRange range);

/** Sets the clip's pitch change in semitones. Returns an error message, or empty. */
juce::String setPitch (te::WaveAudioClip&, double semitones);

void setQuality (te::WaveAudioClip&, Quality);

/** Why setSpeed, stretchTo or setPitch would refuse, or empty: to check before changing anything. */
juce::String checkSpeed (const te::WaveAudioClip&, double speed);
juce::String checkStretch (const te::WaveAudioClip&, tracktion::TimeRange);
juce::String checkPitch (double semitones);

} // namespace label::clipstretch
