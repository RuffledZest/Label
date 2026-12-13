#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** A track's place in the song and its colour (arranging step 4).

    Tracks are listed in the edit's own order, which the timeline, the mixer and project.json all
    follow, so moving a track here moves it everywhere. Both changes go through the edit's undo
    manager.
*/
namespace label::trackorder
{

namespace te = tracktion::engine;

/** The colours the track header offers, as "#rrggbb". New tracks take them in turn. */
const juce::StringArray& palette();

/** Moves the track to just before `before`, or to the end when `before` is null. A move to where
    the track already is changes nothing. Returns "" or what went wrong. */
juce::String move (te::Edit&, te::AudioTrack& track, te::AudioTrack* before);

/** "#rrggbb" (or "rrggbb") as an opaque colour, or nothing if it isn't one. */
std::optional<juce::Colour> parseColour (const juce::String& hex);

/** Sets the track's colour from "#rrggbb" (or "rrggbb"). Returns "" or what went wrong. */
juce::String setColour (te::AudioTrack&, const juce::String& hex);

/** The track's colour as "#rrggbb" (lower case). */
juce::String colourOf (const te::Track&);

} // namespace label::trackorder
