#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <optional>

/** The song's key: a root and a scale, saved with the song (time and pitch, step 6). The pitch
    view tunes a recording's notes to it and stripes the notes outside it.

    Plain terms: a song either has no key (every semitone counts as in tune: "Chromatic") or one
    of a few scales on a root note (A minor, say). It's kept on the edit itself, so it's undoable,
    saved and part of "unsaved changes", like the song's end. */
namespace label::songkey
{

namespace te = tracktion::engine;

struct Key
{
    /** 0 = C ... 11 = B. */
    int root = 0;
    /** One of scales(). */
    juce::String scale;

    bool operator== (const Key&) const = default;
};

/** The scales a song's key can have (the UI's list holds the same names, in this order). */
const juce::StringArray& scales();

/** The song's key, or nothing (Chromatic). */
std::optional<Key> keyOf (const te::Edit&);

/** Why this key can't be the song's, or empty: a root 0-11 and a scale from scales(). */
juce::String check (const Key&);

/** Sets the song's key (nullopt: none) through `undo`. A key check() refuses is not set. */
void setKey (te::Edit&, std::optional<Key>, juce::UndoManager* undo);

/** { root, scale } for the window and project.json, or void when the song has no key. */
juce::var describe (const te::Edit&);

} // namespace label::songkey
