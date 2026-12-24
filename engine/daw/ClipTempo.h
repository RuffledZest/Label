#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <optional>

/** Audio clips that follow the song's tempo (time and pitch, step 2: docs/plan-time.md).

    Plain terms: a clip that follows the tempo knows the tempo its file was played at (its own
    tempo, "bpm"). Where the song's tempo differs, Tracktion plays a stretched copy of the file,
    made in the background (Signalsmith Stretch), so the clip's beats land on the song's beats;
    when the song's tempo changes, the clip stretches again. A clip that doesn't follow the tempo
    plays its file as recorded (daw/PlainAudio), as every clip did before this step. */
namespace label::cliptempo
{

namespace te = tracktion::engine;

/** Whether the clip follows the song's tempo. */
bool follows (const te::WaveAudioClip&);

/** The clip's own tempo: the one its file was played at, in BPM. For a clip that doesn't follow
    the tempo, the one it would follow at if turned on: its file's, else the song's where it starts. */
double bpmOf (const te::WaveAudioClip&);

/** Seconds of the file per second on the timeline where the clip starts: the song's tempo over
    the clip's own when it follows the tempo, else its own speed (daw/ClipStretch; 1 as recorded). */
double speedOf (const te::WaveAudioClip&);

/** The tempo the clip's file says it was played at (loop data, as loop libraries write it), if it
    says and it's a loop (a library's one-shot hit has loop data too, and plays as recorded). */
std::optional<double> fileBpm (const te::WaveAudioClip&);

/** The range a clip's own tempo can be set to (Tracktion takes 30 to 1000). */
constexpr double minBpm = 30.0, maxBpm = 400.0;

/** Tracktion reverses a clip that follows the tempo as if its own tempo were at least 60 of the
    song's beats a minute (60 BPM in 4/4, 30 in 6/8): below that, reversing it would play another
    stretch of its file, so it's refused. */
double minBpmToReverse (const te::Edit&);

/** Makes the clip follow the tempo, or not. On: its own tempo is `bpm`, else the one it had, else
    its file's, else the song's where the clip starts (then nothing changes until the tempo does).
    The clip keeps playing the same stretch of its file, so its length changes where its own
    tempo isn't the song's; a speed of its own (daw/ClipStretch) goes, and is the default for
    its own tempo when its file has none. Off: it plays its file at its own speed again (1), the
    same stretch of it. Undoable through the edit's undo manager. Returns an error message, or empty. */
juce::String setFollows (te::WaveAudioClip&, bool on, std::optional<double> bpm = {});

/** For a file just put on a track (import): it follows the tempo when its file carries loop data
    with a tempo, as loop libraries mean such files to be used. True if it now follows. */
bool followIfLoop (te::WaveAudioClip&);

} // namespace label::cliptempo
