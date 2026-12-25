#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

/** Audio files only the system can decode: a phone's recordings (M4A, AAC, 3GP) and the sound of videos
    (MP4, MOV). Windows does it with Media Foundation, here; macOS with JUCE's CoreAudioFormat, which is
    there already; on Linux they can't be opened.

    A song keeps a WAV copy of such a file, so it plays on every system and seeks exactly. */
namespace label::systemaudio
{
/** Lets `formats` read them, where this system needs that from Label and can do it. */
void addTo (juce::AudioFormatManager& formats);

/** Whether a song keeps a file of this kind as a WAV instead (by its ending). */
bool isKeptAsWav (const juce::File&);

/** A WAV copy of `file` in `folder`, under its name; no file if it can't be read or written. Takes a
    while for a long one: not for the message thread. */
juce::File wavCopy (const juce::File& file, const juce::File& folder, juce::AudioFormatManager& formats);
}
