#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Moving clips in a song whose tempo changes.

    Plain terms: Tracktion keeps a clip's length, and how much of its start is trimmed off, in
    seconds. A clip of notes moved to where the song is slower would cover fewer beats, so its last
    notes would go silent and a trimmed one would play other notes. Notes, and audio that follows the
    tempo, are music: they keep their beats, and so does the space between clips that move together.
    Other audio lasts as long as it does. In a song with one tempo it all comes to the same. */
namespace label::clipmove
{

namespace te = tracktion::engine;

/** Where something at `time` goes when what is at `from` goes to `to`: as many beats on. */
tracktion::TimePosition along (const te::Edit&, tracktion::TimePosition time, tracktion::TimePosition from, tracktion::TimePosition to);
/** The same in seconds. */
double along (const te::Edit&, double time, double from, double to);

/** How long a clip is and how much of its content comes before its start, in beats. */
struct Size
{
    double length = 0, offset = 0;
};

/** Empty for audio that doesn't follow the tempo. */
std::optional<Size> sizeOf (const te::Clip&);

/** Where a clip of this size, or this many seconds long without one, ends when it starts at `start`. */
double endOf (const te::Edit&, double start, const std::optional<Size>&, double seconds);

/** Moves a clip to start at `start`. `size`: what it was when it was copied, if not what it is now. */
void moveTo (te::Clip&, tracktion::TimePosition start, std::optional<Size> size = {});

} // namespace label::clipmove
