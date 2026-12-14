#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "dsp/ChannelInput.h"

/** A channel strip's own controls besides fader and pan (mixing step 1): input trim, phase
    invert, and whether each send taps before or after the fader.

    Trim and invert live on a ChannelInputPlugin at the start of the track's chain, right after
    its instrument, voice or bus return, before the inserts. It is made the first time either is
    changed (a song that never uses them has none), and it isn't a user plugin.

    A send is post-fader when it comes after the track's volume/pan plugin (the default, see
    daw/Sends), pre-fader when it comes right before it, after the inserts.
*/
namespace label::channel
{

namespace te = tracktion::engine;

/** The track's input plugin, or nullptr if it has none yet. */
ChannelInputPlugin* inputOf (te::AudioTrack&);

/** The track's input plugin, made if it has none. Making it is recorded in the undo step that
    is open: open the step for the change that needs it first. */
ChannelInputPlugin* ensureInput (te::AudioTrack&, float initialTrimDb = 0.0f);

float trimDbOf (te::AudioTrack&);
bool isInverted (te::AudioTrack&);

/** Flips the track's polarity. Undoable with the given UndoManager. Turning it off on a track
    with no input plugin changes nothing. (Trim is a parameter: Session sets it like a fader.) */
void setInverted (te::AudioTrack&, bool, juce::UndoManager*);

/** Where a plugin goes in the chain when it's the track's input stage: after a generator
    (instrument, voice or bus return), else first. */
int inputIndex (te::AudioTrack&);

bool isPreFader (te::AuxSendPlugin&);

/** Moves the send before (pre) or after (post) the track's fader. Undoable. */
void setPreFader (te::AuxSendPlugin&, bool pre, juce::UndoManager*);

} // namespace label::channel
