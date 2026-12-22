#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** The sound files a drum kit's pads use (dsp/DrumPads), when the kit leaves its song or comes into
    one: a preset or a track template keeps its own copies next to it, so it still sounds the same
    when the song it was made in is gone; loading it copies them into the song. */
namespace label::drumfiles
{

namespace te = tracktion::engine;

/** Copies a file into a song's audio folder and gives the path a pad keeps ("audio/x.wav"). A file
    already there with the same name and content is used as it is. Empty if it can't be copied. */
juce::String bringIn (const juce::File& file, const juce::File& bundle);

/** For a preset or template: copies the pads' files into `folder` (made anew) and points `state`
    (a drum sampler's; anything else is left alone) at them, relative to folder's parent. A file that
    is missing stays as it is. */
juce::Result collect (juce::ValueTree state, const juce::File& bundle, const juce::File& folder);

/** The other way: brings the files `state` names, relative to `base`, into the song. */
juce::Result adopt (juce::ValueTree state, const juce::File& base, const juce::File& bundle);

} // namespace label::drumfiles
