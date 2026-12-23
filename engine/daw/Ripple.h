#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <set>

/** Ripple editing (arranging step 5).

    With the song's Ripple switch on, an edit to a clip moves what comes after it on the same
    track: moving a clip later or earlier takes the clips after it along, trimming its end pushes
    or pulls them by the change, deleting (or cutting) a clip closes the space it took, and pasting
    or duplicating goes in as an insert (what starts at or after the new clips moves later by
    their length, on each track they land on). Other
    tracks, the tempo map, markers and automation stay where they are. The switch is a mode, saved
    with the song but not an undo step (like looping); the shifts are part of the edit's own undo
    step.
*/
namespace label::ripple
{

namespace te = tracktion::engine;

bool isOn (const te::Edit&);
void setOn (te::Edit&, bool);

/** Moves the clips and take folders on the track that start at or after `from` (seconds) by `by`
    (where the tempo changes, by as many beats as that is at `from`: daw/ClipMove), except the ids in `except` (clips' item ids, folders' ids). Nothing goes before 0. */
void shift (te::AudioTrack&, double from, double by, const std::set<juce::String>& except, juce::UndoManager*);

/** One deleted span on a track, for closeGaps. */
struct Span
{
    te::AudioTrack* track = nullptr;
    double start = 0, end = 0;
};

/** After deleting these spans: what came after each moves up by its length (later ones first, so
    each shift is measured in the song as it was; overlapping spans on a track close as one). */
void closeGaps (std::vector<Span>, juce::UndoManager*);

/** Before inserting into these spans (where the new clips will lie): what starts at or after each
    moves later by its length (earlier ones first; overlapping spans on a track open as one). The
    exact inverse of closeGaps on the same spans: a cut pasted back where it was restores the song,
    and closeGaps takes back an insert that then failed. */
void openGaps (std::vector<Span>, juce::UndoManager*);

} // namespace label::ripple
