#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** Makes an audio clip play its file as recorded, at its own speed, over `range`.

    Plain terms: when Tracktion puts a file on a track, it treats it as a loop to stretch to
    the song's tempo if the file looks like one: a tempo in its name ("Kick 120bpm.wav") or
    loop metadata in the WAV (an ACID chunk, as loop libraries write). Stretching needs a
    time-stretcher Label doesn't ship (Tracktion asks for élastique Pro), so such clips played
    silence. Label has no time-stretching yet (a stage of its own, docs/plan-arrange.md), so
    every audio clip plays as recorded. Call it right after insertWaveClip; the range and
    offset are put back, since Tracktion also resized the clip to the loop's beats. */
inline void playAsRecorded (te::WaveAudioClip& clip, tracktion::TimeRange range, tracktion::TimeDuration offset = {})
{
    if (clip.getAutoTempo())
        clip.setAutoTempo (false);

    if (clip.getAutoPitch())
        clip.setAutoPitch (false);

    clip.setPosition ({ range, offset });
}

} // namespace label
