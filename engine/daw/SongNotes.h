#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** The song's notes: a page of the user's own text (ideas, chords, what's left to mix), saved with
    the song. Kept on the edit itself, as its key is (daw/SongKey), so it's undoable, saved and part of
    "unsaved changes". Optional in project.json ("notes"): builds without it ignore it. */
namespace label::songnotes
{
namespace te = tracktion::engine;

/** As long as the notes can be (characters). */
constexpr int maxLength = 50000;

juce::String textOf (const te::Edit&);

/** Sets them through `undo` (empty: none), cut at maxLength. False when they already were that. */
bool setText (te::Edit&, const juce::String&, juce::UndoManager* undo);
}
