#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** The sound files a drum kit's pads (dsp/DrumPads) or a sampler (dsp/Sampler) use, when it leaves its
    song or comes into one: a preset or a track template keeps its own copies next to it, so it still sounds the same
    when the song it was made in is gone; loading it copies them into the song. */
namespace label::drumfiles
{

namespace te = tracktion::engine;

/** The file to read a sound from: `file` itself, or a repaired copy in the song's audio folder when its
    header is wrong about its length (recording::hasWrongLength), or a WAV of a phone's recording or a
    video (daw/SystemAudio). No file if that can't be made. */
juce::File readable (const juce::File& file, const juce::File& bundle, juce::AudioFormatManager&);

/** Copies a file into a song's audio folder and gives the path a pad keeps ("audio/x.wav"). A file
    already there (or one there with the same name and content) is used as it is. Empty if it can't
    be copied. */
juce::String bringIn (const juce::File& file, const juce::File& bundle);

/** The sounds saved next to a preset or template, in a folder of their own. A save that fails
    anywhere leaves the ones saved before as they were: collect(), put(), write the preset itself,
    then keep(). Without keep(), the destructor puts everything back. */
class SavedSamples
{
public:
    explicit SavedSamples (const juce::File& folder);
    ~SavedSamples();

    /** Copies the files aside and points `state` (a drum sampler's or a sampler's) at where they will be,
        relative to the folder's parent. A missing file's pad stays missing wherever it's loaded. */
    juce::Result collect (juce::ValueTree state, const juce::File& bundle);
    /** Puts the new folder (or none, for a kit without files) in the old one's place. */
    juce::Result put();
    void keep();

private:
    const juce::File folder, fresh, old;
    bool swapped = false;

    JUCE_DECLARE_NON_COPYABLE (SavedSamples)
};

/** The other way: brings the files `state` names, relative to `base`, into the song. */
juce::Result adopt (juce::ValueTree state, const juce::File& base, const juce::File& bundle);

} // namespace label::drumfiles
