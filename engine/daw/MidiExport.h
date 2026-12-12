#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** The song as a Standard MIDI File (type 1), for other DAWs, notation programs and singing tools.

    Plain terms: one MIDI track for the tempo map and time signature, then one per instrument or
    vocal track that has notes, named after it. Each note is placed where it sounds in the song
    (the part of a clip that's showing, so a trimmed clip exports what you hear), at 480 ticks per
    quarter note. A vocal note's lyric goes out as a lyric event at its start, so singing tools can
    read the words back (Label's own MIDI import does). Muted clips and notes are left out; audio
    clips have no notes and aren't exported. Instrument tracks take MIDI channels 1-16 in order,
    skipping 10 (drums in General MIDI). */
namespace label::midiexport
{

namespace te = tracktion::engine;

constexpr int ticksPerQuarterNote = 480;

/** The song as a MIDI file, or nothing (and why) if it has no notes. */
std::optional<juce::MidiFile> songToMidi (te::Edit&, juce::String& error);

/** Writes songToMidi to `file` (replacing it). */
juce::Result write (te::Edit&, const juce::File& file);

} // namespace label::midiexport
