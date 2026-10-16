#pragma once

#include <juce_core/juce_core.h>

#include <optional>

namespace label
{

/** Crash recovery.

    While a song has unsaved changes, its project.json content is written here a
    moment after every edit (and periodically). Saving, or quitting without
    saving on purpose, deletes it. So if this file exists at launch, the last
    session ended without the user deciding what to do with their work, which
    means a crash or a kill, and Label offers to restore it.
*/
namespace recovery
{
    struct Snapshot
    {
        juce::File bundle;      // the .label folder the work belongs to
        bool untitled = false;
        juce::Time savedAt;
        juce::var project;      // project.json content
    };

    juce::File folder();

    /** Atomically replaces the recovery snapshot. */
    juce::Result write (const Snapshot&);

    /** The snapshot left behind by an earlier session, if any. */
    std::optional<Snapshot> find();

    void clear();
}

} // namespace label
