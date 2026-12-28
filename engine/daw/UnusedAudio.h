#pragma once

#include <set>
#include <vector>
#include <juce_core/juce_core.h>

/** Audio in a song's audio/ folder that nothing in the song plays any more: recordings deleted, sounds
    replaced. Label never deletes those by itself (an undo or an earlier version may want them), so a song
    that is recorded into a lot keeps growing (File > Remove Unused Audio...). */
namespace label::unusedaudio
{
/** The names of the files a project.json mentions anywhere (clips, takes, pads, samplers, plugins'
    settings), in lower case. By name only, so a file is taken for used rather than not. */
std::set<juce::String> namesIn (const juce::var& project);

struct Found
{
    std::vector<juce::File> unused;         ///< by the song now, as saved, and every earlier version
    std::vector<juce::File> onlyInVersions; ///< used by earlier versions alone
    juce::StringArray versions;             ///< those versions (songversions ids)
};

/** `project` is the song as it is now. Reads project.json and the earlier versions: not for the message thread. */
Found find (const juce::File& bundle, const juce::var& project);

/** The song's audio that `project` plays, for sending it along (SongPackage). */
bool isUsed (const std::set<juce::String>& names, const juce::File&);

/** How many files in the song's audio/ folder are recordings (named "Vocal Take 2", as Label names them)
    that `project` plays. */
int countRecordings (const juce::File& bundle, const juce::var& project);
}
