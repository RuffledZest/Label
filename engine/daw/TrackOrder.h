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

/** Moves a track or a folder (with its tracks) to just before `before`, into `before`'s folder if
    it is in one. With no `before`: to the end of `into` (a folder), or of the song. A move to where
    the track already is changes nothing. Refused (returns what's wrong, changes nothing): a folder
    into a folder, a bus into a folder. Returns "" when done. */
juce::String move (te::Edit&, te::Track& track, te::Track* before, te::FolderTrack* into = nullptr);

/** Why that move would be refused, or "" (checked by move() too; callers check it first to refuse
    before starting an undo step). */
juce::String problemWith (const te::Edit&, te::Track& track, te::Track* before, te::FolderTrack* into = nullptr);

/** "#rrggbb" (or "rrggbb") as an opaque colour, or nothing if it isn't one. */
std::optional<juce::Colour> parseColour (const juce::String& hex);

/** Sets the track's colour from "#rrggbb" (or "rrggbb"). Returns "" or what went wrong. */
juce::String setColour (te::Track&, const juce::String& hex);

/** The track's colour as "#rrggbb" (lower case). */
juce::String colourOf (const te::Track&);

} // namespace label::trackorder
