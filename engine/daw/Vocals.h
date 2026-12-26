#pragma once

#include "vocal/core/VocalPlugin.h"
#include "vocal/core/VocalNotes.h"
#include <map>

/** Vocal tracks, in Tracktion terms.

    A Vocal track is an audio track of kind "vocal" (see Instruments.h) whose sound
    source is a VocalPlugin. Its notes are ordinary MIDI clips (so moving, trimming,
    copying and the piano roll work as for instruments); each note's lyric is a
    "lyric" property on the note, and its expression (vibrato, glide) more properties
    beside it. The curves drawn in the Vocal Editor (pitch, volume, gender, tension,
    breath) belong to the clip, in beats like its notes, so they move, copy and split
    with it. */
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

vocal::NoteExpression expressionOf (const te::MidiNote&);
void setExpression (te::MidiNote&, const vocal::NoteExpression&, juce::UndoManager*);

/** The note's sound edits (the Vocal Editor's phoneme strip), kept on the note as "sounds"
    (JSON, see vocal::writeSoundEdits) and "soundsFor" (the lyric they were made for). */
vocal::SoundEdits soundEditsOf (const te::MidiNote&);
void setSoundEdits (te::MidiNote&, const vocal::SoundEdits&, juce::UndoManager*);

/** The curves' names in project.json and the UI: "pitch", "volume", "gender", "tension", "breath". */
const char* nameOf (vocal::Param);
std::optional<vocal::Param> paramNamed (const juce::String&);

/** The value range a curve is kept in: pitch ±1200 cents, volume -48..+12 dB, the rest -1..1. */
juce::Range<float> rangeOf (vocal::Param);

/** A clip's curve: (beat from the clip's content start, value) points, sorted. */
using BeatCurve = std::vector<std::pair<double, float>>;
BeatCurve curveOf (const te::MidiClip&, vocal::Param);
/** Replaces a clip's curve (sorted and clamped to its range; empty removes it). */
void setCurve (te::MidiClip&, vocal::Param, BeatCurve, juce::UndoManager*);

/** A clip's own voice, as written (a voice folder's path; empty: the clip sings with its track's
    voice). Kept on the clip, so it moves, copies and splits with it. */
juce::String voicePathOf (const te::MidiClip&);
void setVoicePath (te::MidiClip&, const juce::String&, juce::UndoManager*);

/** The colour a clip's own voice sings in (VocalPlugin::getSpeaker). Goes when the clip's own voice does. */
juce::String speakerOf (const te::MidiClip&);
void setSpeaker (te::MidiClip&, const juce::String&, juce::UndoManager*);

/** The colour a clip sings in: with a voice of its own, that voice's; else its track's. */
juce::String sungSpeakerOf (const te::MidiClip&, const VocalPlugin&);

/** The voice a clip sings with, as written: its own, else its track's (empty: none chosen). */
juce::String sungVoicePathOf (const te::MidiClip&, const VocalPlugin&);

/** A voice path as a folder on this computer; juce::File() for none, or for a path written on
    another system (a song made on Windows, opened on a Mac). */
juce::File folderOfVoicePath (const juce::String&);

/** Voices whose folders aren't where the song looks for them any more (moved, or a song from another
    computer): where each is now, by its path as written. */
using MovedVoices = std::vector<std::pair<juce::String, juce::File>>;

/** What finding one of them tells about the song's others: `missing` is at `found` now. The same
    voice is there wherever the song uses it, and those that were beside it may be beside it still.
    Nothing if `missing` isn't missing, or `found` has another name (then it's another voice). */
MovedVoices movedWith (te::Edit&, const juce::String& missing, const juce::File& found);

/** Points the tracks and clips that sing with those voices at their folders now. Frozen tracks keep
    theirs. Returns how many changed. */
int follow (te::Edit&, const MovedVoices&, juce::UndoManager*);

/** Every note of the track's MIDI clips on the timeline, as the renderer wants them:
    seconds, cut to each clip's visible range. Each note's `source` counts the track's
    notes clip by clip (in the track's clip order), note by note (see sourceOf). */
std::vector<vocal::VocalNote> notesOf (te::AudioTrack&);

/** Which clip and note index a VocalNote::source refers to. */
struct NoteRef { te::MidiClip* clip = nullptr; int index = -1; };
NoteRef sourceOf (te::AudioTrack&, int source);

/** The track's curves on the timeline (each clip's, cut to its visible range) and its
    auto-pitch strength. */
vocal::Expression expressionOf (te::AudioTrack&);

/** Gives the track's renderer its current notes, curves and voices (the track's, and any clip's
    own). Cheap when nothing changed (phrases are cached by content). Returns why a voice can't
    sing, if one can't: the track's voice first, then clips' voices (named by clip). With
    `errorsByVoice`, also fills in each voice's error by its path as written (only those with one). */
juce::String updateRenderer (te::AudioTrack&, std::map<juce::String, juce::String>* errorsByVoice = nullptr);

/** Waits until every vocal track in the edit has rendered (for export). Any thread
    but the message thread. */
bool waitUntilRendered (te::Edit&, int timeoutMs);

} // namespace label::vocals
