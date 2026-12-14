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
    listens to that input instead of its own (its "sidechain trigger"). */

/** True if the effect has a key input: Label's Compressor, or a third-party plugin with a
    sidechain bus that runs inside Label (in a helper it can't receive a second input yet). */
bool hasKey (te::Plugin&);

/** Tracks and buses that can key it: all but its own track, and the buses its track feeds
    (directly or through other buses), which would feed its own sound back into its key. */
juce::Array<te::AudioTrack*> keySources (te::Plugin&);

/** Its key track, or nullptr. */
te::AudioTrack* keyOf (te::Plugin&);

/** Sets the key (nullptr: none) in the edit's undo history, in whatever step is open. False if
    the effect has no key input or that track can't key it. */
bool setKey (te::Plugin&, te::AudioTrack* source);

} // namespace label::sidechain
