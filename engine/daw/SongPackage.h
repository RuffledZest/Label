#pragma once

#include <functional>
#include <vector>
#include <juce_core/juce_core.h>

/** A song in one ZIP file, to send to somebody: its folder with the audio it plays, and a note of the
    voices and plugins it needs (those can't be sent along). Label opens the ZIP itself; unpacked by
    hand, the folder inside is the song. */
namespace label::songpackage
{
struct Package
{
    juce::String name;      ///< the song's
    juce::String json;      ///< its project.json, as it is now
    juce::StringArray voices, plugins;
    std::vector<std::pair<juce::File, juce::String>> files; ///< each file and where it goes in the song's folder ("audio/x.wav")
};

/** The files of a song's folder that go along: its audio, and what frozen tracks and pitch corrections
    play, as far as `project` (its project.json) uses it. Not its cache or earlier versions. Paths are private copies, for another thread. */
std::vector<std::pair<juce::File, juce::String>> filesOf (const juce::File& bundle, const juce::var& project);

/** Writes the ZIP (beside the target first: a failed one leaves an old file alone). */
juce::Result write (const Package&, const juce::File& target, const std::function<bool()>& stop);

/** Whether a file is a ZIP with a song in it. Reads its list of entries. */
bool isPackage (const juce::File&);

/** Unpacks the song into a new folder in `parent` (My Song.label, or My Song (2).label). Takes only the
    files a song has, never one that points out of its folder, and leaves nothing behind if it fails. */
juce::Result unpack (const juce::File& zip, const juce::File& parent, juce::File& bundle, const std::function<bool()>& stop);
}
