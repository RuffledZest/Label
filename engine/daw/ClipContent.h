#pragma once

#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Tempo.h"
#include "daw/WarpMarkers.h"

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

/** Where moments of the clip's file are in its content, which counts in beats when it follows
    the tempo and in seconds otherwise (daw/ClipLoop). */
struct ClipContent
{
    explicit ClipContent (const tracktion::engine::WaveAudioClip& c)
        : clip (c), beats (cliploop::inBeats (c)), perSecond (beats ? cliptempo::bpmOf (c) / 60.0 * tempo::denominatorOf (c.edit) / 4.0 : 1.0 / clipstretch::speedOf (c))
    {
        const auto position = clip.getPosition();
        const auto& tempo = clip.edit.tempoSequence;
        length = beats ? (tempo.toBeats (position.getEnd()) - tempo.toBeats (position.getStart())).inBeats() : position.getLength().inSeconds();

        if (const auto loop = cliploop::loopOf (clip))
        {
            start = loop->start;
            pass = loop->length;
            phase = loop->phase;
        }
        else
        {
            start = position.getOffset().inSeconds() * (beats ? tempo.getBeatsPerSecondAt (position.getStart()) : 1.0);
            pass = length;
        }
    }

    double of (double fileSeconds) const            { return (beats ? warp::atOf (clip, fileSeconds) : fileSeconds) * perSecond; }

    /** The other way: of() only ever rises, so halving the range finds it. */
    double fileSecondsAt (double at, double fileLength) const
    {
        double low = 0, high = fileLength;
        for (int i = 0; i < 60; ++i)
        {
            const auto middle = 0.5 * (low + high);
            (of (middle) < at ? low : high) = middle;
        }
        return 0.5 * (low + high);
    }

    /** The time in the song this far into the clip. */
    tracktion::TimePosition songTime (double intoClip) const
    {
        const auto from = clip.getPosition().getStart();
        if (! beats)
            return from + tracktion::TimeDuration::fromSeconds (intoClip);
        const auto& tempo = clip.edit.tempoSequence;
        return tempo.toTime (tempo.toBeats (from) + tracktion::BeatDuration::fromBeats (intoClip));
    }

    const tracktion::engine::WaveAudioClip& clip;
    const bool beats;
    const double perSecond;
    double start = 0, length = 0, pass = 0, phase = 0;
};

} // namespace label
