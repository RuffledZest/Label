#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Where a track plays: into the master (or its folder), or into a bus of its choice.

    Plain terms: a send gives a bus a copy of a track's sound; an output moves all of it there, so
    several tracks can be mixed as one (every drum through one compressor). The bus's fader, pan,
    mute, solo and effects then act on all of them.

    The song remembers the bus by its number (daw/Sends.h), which never changes. Tracktion names a
    track's destination by the track's place in the list, which does: sync() puts Tracktion's side
    right after any change, undo and redo included.

    A track in a summing folder plays into the folder; its own choice counts again once it is out.
    A bus can play into another bus (drums and percussion into one rhythm bus). A loop, of buses or
    through a sidechain key, is refused (sidechain::reaches follows outputs too). */
namespace label::outputs
{

namespace te = tracktion::engine;

/** The bus the track plays into, or nullptr: the master or its folder. */
te::AudioTrack* busOf (te::AudioTrack&);

/** Why the track can't play into that bus, or empty. */
juce::String check (te::AudioTrack&, te::AudioTrack& bus);

/** Makes the track play into a bus, or (nullptr) into the master again. Undoable; check first. */
void set (te::AudioTrack&, te::AudioTrack* bus);

/** Makes every track of the song play where it should. Quick when nothing changed. */
void sync (te::Edit&);

/** The buses the track's sound goes through on its way to the master, nearest first. */
juce::Array<te::AudioTrack*> busesAfter (te::AudioTrack&);

/** The tracks and buses that play straight into this bus. */
juce::Array<te::AudioTrack*> tracksInto (te::AudioTrack& bus);

/** Takes the output off every track that plays into this bus (it's being deleted): in the open
    undo step, so undoing the delete brings them back. */
void forgetBus (te::Edit&, int busNumber);

/** The bus number a track keeps (-1: none), for saving and copying, whether it counts now or not. */
int savedBusOf (te::AudioTrack&);
void setSavedBus (te::AudioTrack&, int busNumber, juce::UndoManager*);

/** Removes the output from a copy of a track's state (a track template): it names a bus of the
    song it came from. */
void stripFrom (juce::ValueTree trackState);

} // namespace label::outputs
