#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

/** The browser panel's files (design refresh, step 2): which folders it starts from, and what of a
    folder's contents Label can use. Plain listing of one folder at a time, no index: nothing is
    scanned until it's looked at. A folder on a sleeping disk or a network drive can take seconds,
    so Session lists on a thread of its own. */
namespace label::browser
{

/** What Label does with a file: adds it as a clip, imports it as tracks, or opens it. */
enum class Kind { audio, score, song };

const char* nameOf (Kind);

struct Item
{
    juce::String name, path;
    Kind kind = Kind::audio;     // files only
    juce::int64 bytes = 0;       // files only (0 for a song, which is a folder)
};

struct Listing
{
    bool found = false;          // false: the folder is gone or can't be read
    std::vector<Item> folders, files; // each in natural order ("Kick 2" before "Kick 10")
    bool truncated = false;      // more than `most` entries: the rest left out
};

/** The most entries one folder lists. */
constexpr int most = 5000;

/** What is in `folder`: its subfolders, and the files Label can use (`isAudio` says which are audio
    files; MIDI, UST and USTX are scores; a .label bundle is a song, not a folder). Hidden entries
    are left out. `stop`, asked between entries, ends it early. Any thread; `folder` must not be
    shared with another one (a private copy: CLAUDE.md, "Threads and JUCE"). */
Listing list (const juce::File& folder, const std::function<bool (const juce::File&)>& isAudio, const std::function<bool()>& stop = {});

/** How long an audio file is, in seconds; 0 when that can't be told: not audio, a take a crash cut
    off, or a file kept only in the cloud (reading its header would download it). Reads the header
    only, but that can wait for a disk: not on the message thread. */
double lengthOf (const juce::File&, juce::AudioFormatManager&);

struct Place
{
    juce::String name, path;
    bool added = false;          // by the user (so it can be removed)
};

/** Where the browser starts: the user's Music, Documents, Desktop and Downloads (those there are),
    then the folders they added. An added folder that is missing now stays listed (a drive that
    isn't plugged in). Looks at the disk, so not on the message thread. */
std::vector<Place> places (const juce::StringArray& added);

} // namespace label::browser
