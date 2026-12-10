#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <vector>

/** The song's tempo map: a tempo from the start, then any number of changes along the song
    (Vocal Pro step 6).

    Plain terms: Tracktion keeps tempos as settings at beat positions (its TempoSequence) and
    already plays, records, exports and places MIDI and vocal notes through them. This module is
    Label's way to read and edit them, shared by the song file, the commands and the state sent
    to the UI. Every change is a jump to a new tempo (Tracktion's curve 1), not a ramp. Beats
    are Tracktion's (quarter notes at the song's time signature; see the UI's time maths).

    Editing keeps the song in time with its bars: clips and automation after a change keep
    their beat positions (Tracktion remaps them), as tempo.set always did. */
namespace label::tempo
{

namespace te = tracktion::engine;

struct Change
{
    double beat = 0;
    double bpm = 120;
    bool operator== (const Change&) const = default;
};

constexpr double minBpm = 20.0, maxBpm = 999.0;

/** Changes closer than this (in beats) to each other or to the start are refused. */
constexpr double minGapBeats = 1.0 / 16.0;

/** The tempo map, first at beat 0. */
std::vector<Change> changesOf (const te::Edit&);

/** For the UI: [{ "beat", "bpm", "time" (seconds) }, ...], first at beat 0. */
juce::var describe (const te::Edit&);

/** Replaces the whole map (opening a song): the first change's tempo from beat 0, the others
    where they are, sorted; invalid or too-close ones dropped. Nothing is remapped (the song's
    clips are placed after, in their saved seconds). */
void setChanges (te::Edit&, std::vector<Change>);

/** Edits, each one undo step on the edit's undo manager (the caller names it). An empty
    string, or why it was refused. Index 0 is the song's starting tempo: it can't move or go. */
juce::String setBpm (te::Edit&, int index, double bpm);
juce::String add (te::Edit&, double beat, double bpm);
juce::String move (te::Edit&, int index, double beat);
juce::String remove (te::Edit&, int index);

} // namespace label::tempo
