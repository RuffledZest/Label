#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <optional>

/** Bounce in place (mixing step 8): a track's sound written to an audio file and put on a new
    audio track right below it, so its instrument, voice or effects needn't play any more.

    Plain terms: the file is the track's clips through its input trim and its effects, before its
    fader and pan (the Exporter renders it, daw/Exporter's Settings::track). The new track gets
    the old one's fader, pan, their curves and its sends, and sits in the same folder, so the mix
    sounds the same; the old track is muted and kept, so it can be played again or changed. */
namespace label::bounce
{

namespace te = tracktion::engine;

/** Why the track can't be bounced (empty if it can): a bus or a track without clips. */
juce::String problemWith (te::AudioTrack&);

/** The stretch of the song to bounce, in seconds: from its first clip's start to its last
    clip's end, plus tailSeconds for effects and note releases to ring out. */
juce::Range<double> rangeOf (te::AudioTrack&, double tailSeconds);

/** The new audio track below `from`, playing `audio` from startSeconds, with from's fader, pan,
    their curves and its sends; `from` is muted. In whatever undo step is open. */
te::AudioTrack* addTrack (te::AudioTrack& from, const juce::File& audio, double startSeconds, juce::UndoManager*);

} // namespace label::bounce
