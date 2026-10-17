#pragma once

#include "vocal/core/VocalPlugin.h"
#include "vocal/core/VocalNotes.h"

/** Vocal tracks, in Tracktion terms.

    A Vocal track is an audio track of kind "vocal" (see Instruments.h) whose sound
    source is a VocalPlugin. Its notes are ordinary MIDI clips (so moving, trimming,
    copying and the piano roll work as for instruments); each note's lyric is a
    "lyric" property on the note. */
namespace label::vocals
{

namespace te = tracktion::engine;

/** What a note without a lyric sings. */
inline const char* defaultLyric = "a";

/** Makes a vocal track's plugin. */
te::Plugin::Ptr create (te::Edit&);

bool isVocal (const te::Track&);

/** The track's VocalPlugin, or nullptr. */
VocalPlugin* pluginOf (te::AudioTrack&);

juce::String lyricOf (const te::MidiNote&);
void setLyric (te::MidiNote&, const juce::String&, juce::UndoManager*);

/** Every note of the track's MIDI clips on the timeline, as the renderer wants them:
    seconds, cut to each clip's visible range. */
std::vector<vocal::VocalNote> notesOf (te::AudioTrack&);

/** Gives the track's renderer its current notes and voicebank. Cheap when nothing
    changed (phrases are cached by content). Returns the voicebank error, if any. */
juce::String updateRenderer (te::AudioTrack&);

/** Waits until every vocal track in the edit has rendered (for export). Any thread
    but the message thread. */
bool waitUntilRendered (te::Edit&, int timeoutMs);

} // namespace label::vocals
