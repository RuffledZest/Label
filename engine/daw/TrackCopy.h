#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Copies of whole tracks: Duplicate Track, and the starting point of a track template. */
namespace label::trackcopy
{

namespace te = tracktion::engine;

/** The track's state as the user set it, on its own: plugins write their current settings first,
    and an automated control has the user's value, not where the curve left it during playback.
    Its curves are left out.
    The ids in it are still the original's. */
juce::ValueTree settledStateOf (te::AudioTrack&);

/** The next free name in a row: "Bass" gives "Bass 2", "Bass 2" gives "Bass 3". */
juce::String nextName (const te::Edit&, const juce::String& name);

/** A copy of the track right below it: its clips and takes, instrument, effects, mix, sends, keys
    and automation, under the next free name. Not copied: its freeze (the copy plays live), a
    recording input, and an automation mode that writes. Null (with `error`) for a bus or a failure.
    Goes through the edit's undo manager. */
te::AudioTrack* duplicate (te::AudioTrack&, juce::String& error);

} // namespace label::trackcopy
