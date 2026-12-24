#pragma once

#include <atomic>
#include <tracktion_engine/tracktion_engine.h>
#include <vector>

/** Audio files a song plays that aren't where it expects them: moved, renamed or deleted outside
    Label, or left behind when the song's folder was copied by hand.

    A song keeps its audio in its own folder, so a file that is found again is copied back to where the
    song expects it. Nothing in the song changes (and there is nothing to undo): every clip and take
    that plays the file has it again. */
namespace label::missingfiles
{
namespace te = tracktion::engine;

struct Missing
{
    juce::File file;
    juce::StringArray clips;    // the names of the clips and takes that play it, and of tracks whose pads or sampler do
    double seconds = 0;         // how much of it they need, from its start
};

/** The song's missing audio, each file once, in track order. `bundle`: the song's folder. */
std::vector<Missing> find (te::Edit&, const juce::File& bundle);

/** Looks through a folder and those inside it for files with the names of the missing ones, long
    enough for what plays them. Safe on a worker thread (it touches no song); ends early when `stop`
    is set. Returns a file for each of `wanted`, or none (File()). */
std::vector<juce::File> lookIn (const juce::File& folder, const std::vector<Missing>& wanted, juce::AudioFormatManager&, const std::atomic<bool>& stop);

/** Why `candidate` can't stand in for a missing file (another kind of file, not audio, too short), or
    ok. Its name may differ. */
juce::Result canReplace (const Missing&, const juce::File& candidate, juce::AudioFormatManager&);

/** Copies `found` to where the song expects the missing file. Only into the song's own folder
    (`bundle`), and never over a file that is there. */
juce::Result putBack (const Missing&, const juce::File& found, const juce::File& bundle);
}
