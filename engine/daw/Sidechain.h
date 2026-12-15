#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label::sidechain
{

namespace te = tracktion::engine;

/** Sidechain keys (mixing step 3): an effect that reacts to another track's sound, like a
    compressor on the bass that ducks when the kick plays ("Key: Kick").

    Plain terms: the effect still processes its own track; the key track only drives it (for the
    Compressor, its level decides how much to turn down). Tracktion routes the key track's
    output to the effect's extra input (Plugin::setSidechainSourceID); the Compressor then
    listens to that input instead of its own (its "sidechain trigger"), and the Gate opens and
    closes with the key's sound. */

/** True if the effect has a key input: Label's Compressor or Gate on a track or bus. (Third-party
    plugins with a sidechain bus come later, with a way to pick their key from their window;
    the master's chain has no track to take a key into.) */
bool hasKey (te::Plugin&);

/** True if a's sound reaches b: through sends to buses, and through keys (a track keying an
    effect on another reaches that one), as far as they go. */
bool reaches (te::AudioTrack& a, te::AudioTrack& b, const te::Plugin* ignoringKeyOf = nullptr);

/** Tracks and buses that can key it: all but its own track and the ones its track's sound
    already reaches (by sends or other keys), which would feed its own sound back into its key. */
juce::Array<te::AudioTrack*> keySources (te::Plugin&);

/** Its key track, or nullptr. */
te::AudioTrack* keyOf (te::Plugin&);

/** Sets the key (nullptr: none) in the edit's undo history, in whatever step is open. False if
    the effect has no key input or that track can't key it. */
bool setKey (te::Plugin&, te::AudioTrack* source);

/** Takes away every key that a track drives (it's being deleted): in the open undo step, so
    undoing the delete brings the keys back with it. */
void forgetSource (te::AudioTrack& source);

/** Removes keys from a copy of a track's state (a track template): they name tracks of the song
    it came from. */
void stripKeys (juce::ValueTree trackState);

} // namespace label::sidechain
