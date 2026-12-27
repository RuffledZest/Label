#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <optional>
#include <vector>

/** Take folders: several recordings of one part, and the comp made from them.

    A take folder sits on an audio track like a clip. It holds its takes (each a recording, at
    the time it was recorded) and the comp: which take plays when, as segments that cover the
    folder from start to end. Swiping across a take in the Takes editor makes that take play
    there; the joins between takes crossfade.

    Plain terms: Tracktion has a take/comp system of its own, but it depends on Tracktion's
    project database, which Label doesn't use. So the folder is Label's own data, kept on the
    track's state (saved, undoable), and what plays is ordinary clips: one per comp segment,
    overlapping by a few milliseconds at each join with fades. Every change rebuilds those
    clips from the folder (realise), so they always match it.

    A folder appears when takes pile up: loop recording (one take per pass), punching in over a
    clip, or recording over audio already on the track. Each existing clip that a new take
    overlaps becomes a take of the folder, so nothing recorded earlier is lost. */
namespace label::takes
{

namespace te = tracktion::engine;

/** Overlap of two takes at a join, faded out and in (equal power). */
constexpr double crossfadeSeconds = 0.010;

/** One recording in a folder. Times are seconds on the timeline. */
struct Take
{
    int id = 0;
    juce::String name;
    juce::File file;
    double start = 0, end = 0;
    double offset = 0;          ///< where `start` is in the file (seconds on the timeline at `speed`)
    double gainDb = 0;
    /** A clip folded into a folder keeps how it played (daw/ClipStretch): its speed (seconds of the
        file per second on the timeline; a clip that followed the tempo keeps the speed it had),
        its pitch change in semitones, and "faster" for the stretcher's cheaper quality. */
    double speed = 1, pitch = 0;
    juce::String quality;

    bool covers (double from, double to) const  { return from >= start - 1.0e-9 && to <= end + 1.0e-9; }
};

/** Which take plays from start to end (take -1: silence). */
struct Segment
{
    double start = 0, end = 0;
    int take = -1;

    bool operator== (const Segment&) const = default;
};

struct Folder
{
    juce::String id, name;
    double start = 0, end = 0;
    std::vector<Take> takes;    ///< oldest first
    std::vector<Segment> comp;  ///< sorted, contiguous, covering [start, end]
    int nextTakeNumber = 1;

    const Take* find (int takeId) const;

    /** From the earliest take start to the latest take end: as far as the folder can be widened. */
    juce::Range<double> extent() const;
};

//==============================================================================
// Folder maths (no Tracktion; unit-tested on their own).

/** Tidies the comp: clipped to the folder, gaps silent, a take only where it has audio,
    neighbours with the same take merged. */
void normalise (Folder&);

/** Makes `takeId` play from `from` to `to` (only where it has audio). */
void swipe (Folder&, int takeId, double from, double to);

/** Adds recordings as takes ("Take 3", ...), each playing over its whole range (the newest wins),
    and widens the folder to cover them. Returns their ids. */
std::vector<int> addTakes (Folder&, std::vector<Take>);

/** Takes a take out. Where it played, the newest other take with audio there plays instead. */
void removeTake (Folder&, int takeId);

/** The folder moved by dt seconds. */
Folder shifted (Folder, double dt);

/** The folder cut down (or widened, as far as its takes reach) to [from, to]. A widened edge
    continues the take that played at it. */
Folder trimmed (Folder, double from, double to);

/** One clip that plays a comp segment, crossfaded with its neighbours. */
struct ClipPlan
{
    int take = -1;
    double start = 0, end = 0, offset = 0;
    double fadeIn = 0, fadeOut = 0;
};

/** The clips that play the comp. */
std::vector<ClipPlan> plan (const Folder&);

//==============================================================================
// Folders on tracks.

/** The folders on a track. */
std::vector<Folder> foldersOf (const te::AudioTrack&);

/** The folder with this id anywhere in the song, and its track. */
std::optional<Folder> findFolder (te::Edit&, const juce::String& id, te::AudioTrack** trackOut = nullptr);

/** The folder a clip plays part of ("" for an ordinary clip). */
juce::String folderIdOf (const te::Clip&);

/** Stores the folder on the track (replacing one with the same id, or moving it from another
    track) and rebuilds the clips that play it. */
void store (te::AudioTrack&, const Folder&, juce::UndoManager*);

/** Removes a folder and the clips that play it. */
void remove (te::Edit&, const juce::String& id, juce::UndoManager*);

/** True for a folder's own state on a track (a child of the track's state). */
bool isFolderState (const juce::ValueTree&);

/** Turns a folder into ordinary clips (what it plays now) and drops its takes. The recordings
    stay in the song's audio folder. */
void flatten (te::Edit&, const juce::String& id, juce::UndoManager*);

/** A copy of the folder's track right below it (its effects, mix and sends too: daw/TrackCopy) with one
    whole take on it as an ordinary clip, and nothing else, so takes can play together. The folder keeps
    its take. Null (with `error`) if the track can't be copied. */
te::AudioTrack* copyToNewTrack (te::AudioTrack&, const Folder&, int takeId, juce::String& error, juce::UndoManager*);

/** Points takes recorded inside `from` (a song folder) at the same files inside `to` (Save As
    copies the audio). Not undoable, like the clips' own sources. */
void relocate (te::Edit&, const juce::File& from, const juce::File& to);

/** A new folder id, unique in the edit. */
juce::String newId (te::Edit&);

/** A recording just made on `track`: the clip Tracktion inserted (with its loop passes as
    Tracktion takes, if any). Overlapping clips and folders on the track merge with it into a
    folder; a lone take stays an ordinary clip. Returns the folder's id, or "" if there is none. */
juce::String addRecording (te::AudioTrack&, te::WaveAudioClip& recorded, juce::UndoManager*);

/** Folder state, as kept on the track (also what the clipboard holds). */
juce::ValueTree toState (const Folder&);
Folder fromState (const juce::ValueTree&);

} // namespace label::takes
