#pragma once

#include <functional>
#include <vector>
#include <juce_core/juce_core.h>

/** Writes files of a ZIP somebody sent into a new folder (SongPackage, VoiceZip). */
namespace label::unzip
{
struct Item
{
    int entry;          ///< in the ZIP's list
    juce::String path;  ///< in the folder, with "/"
};

/** Whether a file can have this name on every system ("." and ".." can't). */
bool isPlainName (const juce::String& name);

/** Whether every part of a path is a plain name, so it can't lead out of its folder. */
bool isPlainPath (const juce::String& path);

/** The name without what a folder's can't have; `otherwise` if nothing is left. */
juce::String folderNameFor (const juce::String& name, const juce::String& otherwise);

/** Creates `target` (which mustn't exist) with the files. Checks the free space first, and leaves
    nothing behind if it fails or is stopped. `zipName` is for the messages. */
juce::Result into (juce::ZipFile&, const std::vector<Item>&, const juce::File& target, const juce::String& zipName, const std::function<bool()>& stop);
}
