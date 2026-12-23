#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Several clips of a track made into one (Join Clips).

    MIDI and vocal clips: one clip from the first one's start to the last one's end that plays what
    they played: their notes as heard (a note cut by a clip's edge stays cut, and one a split cut in
    two is whole again), controller lanes and vocal curves. Audio clips join when they are pieces of
    one recording that follow each other exactly, as after a split; anything else would need a new
    file, which Bounce in Place makes. */
namespace label::clipjoin
{

namespace te = tracktion::engine;

/** Why these can't be joined, or empty when they can. Changes nothing. */
juce::String problemWith (const juce::Array<te::Clip*>&);

/** Joins them into the first (in time), which keeps its name, and removes the others. In whatever
    undo step is open. Null when problemWith() has something to say. */
te::Clip* join (juce::Array<te::Clip*>, juce::UndoManager*);

} // namespace label::clipjoin
