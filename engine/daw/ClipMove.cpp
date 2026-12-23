#include "daw/ClipMove.h"
#include "daw/ClipLoop.h"

namespace label::clipmove
{

using tracktion::BeatDuration;
using tracktion::TimeDuration;
using tracktion::TimePosition;

namespace
{
    bool oneTempo (const te::Edit& edit)    { return edit.tempoSequence.getNumTempos() < 2; }
}

TimePosition along (const te::Edit& edit, TimePosition time, TimePosition from, TimePosition to)
{
    if (oneTempo (edit))
        return time + (to - from);

    const auto& tempo = edit.tempoSequence;
    return tempo.toTime (tempo.toBeats (time) + (tempo.toBeats (to) - tempo.toBeats (from)));
}

double along (const te::Edit& edit, double time, double from, double to)
{
    return along (edit, TimePosition::fromSeconds (time), TimePosition::fromSeconds (from), TimePosition::fromSeconds (to)).inSeconds();
}

std::optional<Size> sizeOf (const te::Clip& clip)
{
    if (! cliploop::inBeats (clip))
        return {};

    const auto& tempo = clip.edit.tempoSequence;
    const auto position = clip.getPosition();
    return Size { (tempo.toBeats (position.getEnd()) - tempo.toBeats (position.getStart())).inBeats(),
                  position.getOffset().inSeconds() * tempo.getBeatsPerSecondAt (position.getStart()) };
}

double endOf (const te::Edit& edit, double start, const std::optional<Size>& size, double seconds)
{
    if (! size.has_value())
        return start + seconds;

    const auto& tempo = edit.tempoSequence;
    return tempo.toTime (tempo.toBeats (TimePosition::fromSeconds (start)) + BeatDuration::fromBeats (size->length)).inSeconds();
}

void moveTo (te::Clip& clip, TimePosition start, std::optional<Size> size)
{
    start = juce::jmax (TimePosition(), start);

    if (! size.has_value() && ! oneTempo (clip.edit))
        size = sizeOf (clip);
    if (! size.has_value() || ! cliploop::inBeats (clip))
        return clip.setStart (start, false, true);

    const auto end = endOf (clip.edit, start.inSeconds(), size, 0);
    clip.setPosition ({ { start, TimePosition::fromSeconds (end) },
                        TimeDuration::fromSeconds (size->offset / clip.edit.tempoSequence.getBeatsPerSecondAt (start)) });
}

} // namespace label::clipmove
