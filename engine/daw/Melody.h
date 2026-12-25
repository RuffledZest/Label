#pragma once

#include "daw/AudioPitch.h"

#include <tracktion_engine/tracktion_engine.h>

#include <vector>

/** A tune sung, hummed or played in a recording, written as notes: hum an idea and hear a synth or
    a voice take it over.

    Plain terms: daw/AudioPitch finds the notes (one at a time: a voice, a flute, a bass line, not
    chords). Here they become notes of a scale, on whole semitones, where the clip plays them in the
    song: its trim, repeats, speed, warp markers, pitch change and pitch edits all count. Timing and
    lengths stay as performed (Quantize is a step of its own). */
namespace label::melody
{

namespace te = tracktion::engine;

/** Why this clip can't be written as notes, or empty when it can. */
juce::String problemWith (const te::WaveAudioClip&);

/** How far off concert pitch the whole performance is, in semitones (-0.5 to 0.5; 0 when its notes
    don't agree on it). Someone humming alone drifts from A 440: rounding each note by itself would
    then put neighbours that were sung alike on different keys. */
double tuningOf (const std::vector<audiopitch::Note>&);

/** The same notes on whole semitones, that tuning taken off. A note cut in two only because it slid
    is one note again. */
std::vector<audiopitch::Note> onKeys (const std::vector<audiopitch::Note>&);

/** The notes found in the clip's recording (seconds of the file) that the clip plays, as they sound. */
std::vector<audiopitch::Note> heardIn (const te::WaveAudioClip&, const std::vector<audiopitch::Note>& found);

/** Puts a MIDI clip on `track` where the audio clip is, playing `notes` (as onKeys gives them), and
    mutes the audio clip. Undoable through the edit's undo manager. Null if there was nothing to write. */
te::MidiClip* write (te::WaveAudioClip&, const std::vector<audiopitch::Note>& notes, te::AudioTrack& track);

} // namespace label::melody
