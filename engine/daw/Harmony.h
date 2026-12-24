#pragma once

#include "ai/Music.h"

#include <tracktion_engine/tracktion_engine.h>

#include <optional>
#include <vector>

/** Backing vocals from a vocal line: harmonies and doubles.

    Plain terms: each part is a copy of the vocal track (its words, curves, voice, effects and sends)
    whose notes are moved by steps of the song's key: a third above C is E in C major and E flat in
    C minor, so the part stays in the key as a singer's would. A double keeps the notes and sings
    them a little differently, because an exact copy only makes the voice louder. The parts are
    ordinary notes on ordinary tracks, to be changed like any others. */
namespace label::harmony
{

namespace te = tracktion::engine;

struct Part
{
    const char* id;
    const char* name;   // added to the track's name
    int steps;          // of the key: 7 is an octave, 0 a double
    float pan;
};

/** The parts there are, in the order they're offered (the dialog's list holds the same ids). */
const std::vector<Part>& parts();
const Part* partNamed (const juce::String& id);

/** A new part starts this much quieter than the lead. */
constexpr float levelDb = -6.0f;

/** Whether the part needs a key (an octave and a double don't). */
bool needsKey (const Part&);

/** The seven-note key to harmonise in: the song's (a pentatonic one as the major or minor scale it
    is part of), else the one the song's notes are most likely in. Null when there are no notes. */
struct SongKey { ai::music::Key key; bool guessed = false; };
std::optional<SongKey> keyFor (te::Edit&);

/** Where `pitch` goes, `steps` up or down the key. A note outside the key goes to the key's note
    whose distance is nearest the usual one. */
int noteFor (int pitch, int steps, const ai::music::Key&);

/** Adds the part right below `lead` as a copy of it. Null (with `error`) if it couldn't be made.
    Goes through the edit's undo manager. */
te::AudioTrack* add (te::AudioTrack& lead, const Part&, const ai::music::Key&, juce::String& error);

/** Makes a track's performance a little different from the one it was copied from: each note starts up to
    15 ms early or late (notes sung in one breath stay joined), and the pitch wanders up to 8 cents. */
void loosen (te::AudioTrack&, int seed);

} // namespace label::harmony
