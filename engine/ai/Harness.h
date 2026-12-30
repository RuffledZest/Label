#pragma once

#include "ai/Music.h"

#include <juce_core/juce_core.h>

/** The music harness's context (docs/plan-ai.md): what the AI is told with every request, so a
    musician's "this", "here", "the chorus" or "it doesn't feel right" lands on the right notes
    without the AI having to look first.

    Built from the song state (Session's project.state) and the user's focus (what the page
    knows: the selection and the clip open in the editor; the playhead and loop range come from
    the song state). Bars are counted from 1, as musicians count. */
namespace label::ai
{

/** What the user is looking at, from the page. */
struct Focus
{
    juce::StringArray selectedClips;
    juce::String editorClip;    // the clip open in the piano roll, if any
};

Focus focusFrom (const juce::var& json);   // { selection: [ids], editorClip: id }

/** Every MIDI note of the song in song beats (clip start + note start), for keys and chords. */
std::vector<music::Note> songNotes (const juce::var& song, bool includeVocals);

/** Whether a track (of the song's state) plays drums: each pitch is a drum, not a note. */
bool playsDrums (const juce::var& track);

/** The song, compact: tempo, time signature, the key Label hears (and how sure), chords by bar,
    each track with its clips by bar (note count, range, lyrics), the master, the playhead, the
    loop range; then what the user has selected or open. A few hundred words for a typical song. */
juce::String describeContext (const juce::var& song, const Focus&);

/** "bar 3" for beat 8 in 4/4 (counted from 1); "bar 3, beat 2" off the bar line. */
juce::String barOf (double beat, int beatsPerBar);

class SongTime;
/** The same on the song's time signatures, changes included (arranging step 2). */
juce::String barOf (double beat, const SongTime&);

} // namespace label::ai
