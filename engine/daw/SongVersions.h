#pragma once

#include <juce_core/juce_core.h>

#include <vector>

/** A song's earlier versions: each save that changes something first puts the project.json it is about
    to replace in the song's versions/ folder, so a save can be taken back later (File → Earlier
    Versions…). Only that text is kept, not audio: a saved song's audio files stay in its audio/ folder.

    Of many saves close together only some stay (worthKeeping), so the list goes back days without
    filling the disk. */
namespace label::songversions
{

struct Version
{
    juce::String id;         // its file's name
    juce::Time savedAt;
};

juce::File folderIn (const juce::File& bundle);

/** Keeps the project.json that is in the bundle now, unless `next` (the file that will replace it) holds the same.
    A failure is logged, and never stops the save. */
void keepCurrent (const juce::File& bundle, const juce::File& next);

/** Newest first. */
std::vector<Version> list (const juce::File& bundle);

/** Reads one; fails when it's gone or damaged. */
juce::Result read (const juce::File& bundle, const juce::String& id, juce::var& project);

/** Which of these (newest first) stay: the five newest; before them one per ten minutes for a day, then
    one per day; never more than 60. */
std::vector<bool> worthKeeping (const std::vector<juce::Time>& savedAt);

} // namespace label::songversions
