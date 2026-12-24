#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <functional>
#include <optional>
#include <vector>

/** The song as a DAWproject file (.dawproject), the open format several DAWs read:
    https://github.com/bitwig/dawproject (MIT). It's a ZIP file with the song as XML
    (project.xml), its title (metadata.xml) and the audio its clips play.

    Plain terms: everything that has an equivalent there goes along: tracks, folders (summing and
    VCA), buses and sends, faders, pans, mutes and solos with their automation, notes and controller
    lanes, audio clips with their fades, stretching and warp markers, song markers, tempo and time
    signature changes. Times count in quarter notes, whatever the song's own beat is. What repeats
    is written out repeat by repeat, since not every program reads loops the same way.

    A clip that's reversed or has a gain of its own plays a copy of its file made for it, so it
    sounds the same everywhere. What can't go along is listed (Song::leftOut) for the window to say.

    It's done in two steps: read() looks at the song (message thread, quick), and write() makes the
    file from what it found (any thread; it copies the audio, so it can take a while). */
namespace label::dawproject
{

namespace te = tracktion::engine;

/** An audio file to go into the ZIP. */
struct Media
{
    juce::File source;
    juce::String path;          ///< in the ZIP ("audio/Drums.wav")
    bool reversed = false;
    float gainDb = 0.0f;

    /** Whether it's a new WAV file rather than the source as it is. */
    bool isRemade() const;
};

struct Song
{
    juce::String project, metadata;     ///< the two XML files
    std::vector<Media> media;
    /** What the song has that the file doesn't: "plugins" (instruments and effects), "voices"
        (vocal tracks go as notes), "pitch" (clips' pitch changes), "trim" (input trim and phase),
        "missing" (clips whose file can't be read). */
    juce::StringArray leftOut;
};

/** What the file will hold, or nothing (and why) if the song is empty. */
std::optional<Song> read (te::Edit&, juce::String& error);

/** Writes the file (replacing it, once all of it is written). `stop`, checked while copying, ends
    it early and leaves nothing behind. */
juce::Result write (const Song&, const juce::File& target, juce::AudioFormatManager&, const std::function<bool()>& stop = {});

} // namespace label::dawproject
