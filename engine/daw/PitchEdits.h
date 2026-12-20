#pragma once

#include "daw/PitchRender.h"

#include <tracktion_engine/tracktion_engine.h>

#include <functional>
#include <vector>

/** Pitch corrections on an audio clip (time and pitch, step 6, part 3: docs/plan-time.md).

    Plain terms: a clip's pitch edits are a list of stretches of its recording, each moved by some
    semitones (daw/PitchRender::Shift; seconds in the recording). They live on the clip and go
    through the undo history like any edit. What plays is a corrected copy of the recording,
    rendered in the background into the song's pitch/ folder under a name made from the
    recording and the edits, so each set of edits is rendered once and undo can go straight back
    to a copy made before. The clip keeps its original recording's path beside it: saved songs
    store the original and the edits (never the copy), and analysis (its notes, its hits) reads
    the original.

    Swapping the clip to a copy, or back to the original, isn't an edit of its own: it follows the
    edits (sync), outside the undo history, whenever they change or the song opens. Until a copy
    is ready the clip plays what it played before. */
namespace label::pitchedits
{

namespace te = tracktion::engine;
using Shift = pitchrender::Shift;

/** How far past the recording's end an edit may reach (seconds): two of daw/AudioPitch's frames
    (a note found running to the end ends on the frame after it). */
constexpr double endSlack = 0.01;

/** The furthest a stretch can be moved, either way (semitones). */
constexpr double maxSemitones = 24.0;

/** Whether an edit does nothing (moves by 0 and flattens nothing): such edits are dropped. */
bool isNothing (const Shift&);

/** Whether a change to `property` of a clip's state is a change of its pitch edits. */
bool isEditsProperty (const juce::Identifier& property);

/** Whether the clip has edits and doesn't play their corrected copy yet (it's being made). */
bool isWaitingForCopy (const te::WaveAudioClip&, const juce::File& bundle);

/** The clip's edits, in order (none: it plays its recording as it is). */
std::vector<Shift> editsOf (const te::WaveAudioClip&);

/** Why `setEdits` would refuse these, or empty: each stretch inside the recording, longer than
    10 ms, not overlapping the next, at most maxSemitones either way, drift 0 to 1; not on a reversed clip or a
    take folder's clip. */
juce::String checkEdits (const te::WaveAudioClip&, const std::vector<Shift>&);

/** As checkEdits without the recording's length (a song opened while it's missing keeps its
    edits as saved, for when it's found again). */
juce::String checkSavedEdits (const te::WaveAudioClip&, const std::vector<Shift>&);

/** Deletes the corrected copies in `bundle`'s pitch folder that nothing in the song refers to
    (left by edits undone or changed before the song was saved). Not when recovering: the song
    on disk may still play one. */
void removeUnused (te::Edit&, const juce::File& bundle);

/** Replaces the clip's edits (through `undo`; edits that do nothing are dropped). Doesn't
    change what plays: sync does (call it after). */
void setEdits (te::WaveAudioClip&, std::vector<Shift>, juce::UndoManager* undo);

/** The clip's own recording (its source when it has no edits). */
juce::File originalOf (const te::WaveAudioClip&);

/** Where a song keeps its corrected copies. */
juce::File folderIn (const juce::File& bundle);

/** The corrected copy of `original` with `edits`, in `bundle`'s pitch/ folder (it may not exist
    yet). Named by the recording's file name and size and the edits: a recording replaced by
    another of the same name and size isn't noticed. */
juce::File copyFor (const juce::File& original, const std::vector<Shift>& edits, const juce::File& bundle);

/** Points the clip at what its edits say should play, outside the undo history: its original
    with no edits; its corrected copy once that file exists. A clip given its first edits
    remembers what it plays now as its original. Returns the copy still to be rendered
    (the clip keeps playing what it did), or an empty File when nothing is left to do. With
    `compare`, it plays its recording, edits and all kept (comparing corrected and not), and
    still returns a copy that's missing (made meanwhile, it plays once Compare ends). */
juce::File sync (te::WaveAudioClip&, const juce::File& bundle, bool compare = false);

/** Renders `original` with `edits` into `target` (a WAV, 32-bit float, written whole and then
    moved in place, so a copy is never half there). Slow; safe on any thread. False if it couldn't
    (unreadable, unwritable, or stopped). */
bool renderTo (const juce::File& original, const std::vector<Shift>& edits, const juce::File& target,
               juce::AudioFormatManager&, const std::function<bool()>& stop = {});

/** Save As: the clips' original paths from oldBundle move to newBundle (the audio and pitch
    folders are copied along, see Project::saveAs). Not in the undo history. */
void relocate (te::Edit&, const juce::File& oldBundle, const juce::File& newBundle);

/** The clip's original as saved (project.json) or put back: sets the clip's source to it and its
    edits as they were, outside the undo history (a song being opened); sync then finds the copy. */
void restore (te::WaveAudioClip&, const juce::File& original, std::vector<Shift> edits);

} // namespace label::pitchedits
