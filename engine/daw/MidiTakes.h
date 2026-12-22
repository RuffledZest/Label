#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** MIDI takes (arranging step 6c): loop-recording MIDI keeps each pass as a take of one clip, and
    the clip plays one of them.

    Plain terms: the clip's own notes (and controller lanes) are the take that plays, so the piano
    roll, playback and export all work on it as on any clip. The other takes are kept as data on
    the clip (one property holding them as JSON, like markers on the song): choosing another take
    swaps its notes in, deleting one drops it from the list. Each is one undoable edit, and the
    takes are saved with the song.

    Tracktion records a loop's passes as takes of its own (a list of note lists inside the clip,
    when neither "merge" nor "replace" is on, daw/MidiInput). Its list can come back in another
    order after an undo, so straight after a recording Label turns those passes into its own takes
    (fromRecording). MIDI already on the track under the new clip gives up that stretch and becomes
    the first take, as audio does with take folders: nothing recorded earlier is lost. */
namespace label::miditakes
{

namespace te = tracktion::engine;

/** A recording keeps at most this many passes (the newest); takes that were there before it are
    always kept. */
constexpr int maxTakes = 64;

/** How many takes the clip has (1 for a plain clip), and which one plays (0-based). */
int count (const te::MidiClip&);
int current (const te::MidiClip&);

/** Both at once: the stored takes are read once (a dense take is a lot of JSON to read). */
struct Summary { int count = 1, current = 0; };
Summary summaryOf (const te::MidiClip&);

/** Every controller event (CCs, pitch bend, aftertouch, program changes, ...: what Label shows and
    what it doesn't) as Tracktion keeps it, flat: [beat, type, value, metadata, ...]. */
juce::var eventsOf (const te::MidiList&);

/** Replaces every controller event with these. */
void setEvents (te::MidiList&, const juce::var& events, juce::UndoManager*);

/** One take's content: { "notes": [...], "events": [beat, type, value, metadata, ...] }. Notes as
    in project.json (on a vocal track they keep their lyrics and how they're sung); events are
    every controller event as Tracktion keeps it (CCs, pitch bend, aftertouch, program changes:
    shown in a lane or not), so switching takes swaps all of them and no lane size limit applies.
    A take of a vocal clip also has "curves" (the Vocal Editor's, as in project.json); this
    function, for a bare note list, never writes them. */
juce::var contentOf (const te::MidiList&, bool vocal);

/** Replaces a note list's notes and every controller event with `content`'s. */
void setContent (te::MidiList&, const juce::var& content, juce::UndoManager*);

/** Every take's content, oldest first (the playing one as it is now, curves included). */
juce::Array<juce::var> contentsOf (const te::MidiClip&);

/** Makes the clip's takes these (oldest first), playing `playing` (clamped). One content makes a
    plain clip. */
void setTakes (te::MidiClip&, const juce::Array<juce::var>& contents, int playing, juce::UndoManager*);

/** Plays take `index`. False if there's no such take. */
bool select (te::MidiClip&, int index, juce::UndoManager*);

/** Deletes take `index`; the one before it plays if it was playing. With one take left the clip is
    plain. Returns an error message (a clip's only take can't go), or empty. */
juce::String remove (te::MidiClip&, int index, juce::UndoManager*);

/** Keeps only the playing take: the clip is plain again. */
void keepOnlyPlaying (te::MidiClip&, juce::UndoManager*);

/** Straight after a recording made in takes mode: Tracktion's passes become the clip's takes, and
    the other MIDI clips on its track that it overlaps give up that stretch, what they played there
    (notes, events with the value in effect where each starts being heard, vocal curves) becoming
    the first takes: one, or as many as the most takes one of those clips had (take k holds each
    clip's take k), so recording again over takes keeps them all. The newest pass plays. */
void fromRecording (te::MidiClip& recorded, juce::UndoManager*);

/** For project.json: the takes ({ "takes": [...], "take": playing }) or void for a plain clip. */
juce::var toJson (const te::MidiClip&);
/** Restores what toJson wrote (after the clip's own notes are loaded). Bad entries are skipped. */
void fromJson (te::MidiClip&, const juce::var& takes, const juce::var& playing);

} // namespace label::miditakes
