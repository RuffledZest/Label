#pragma once

#include "daw/Project.h"
#include <map>
#include <memory>

/** A DAWproject file (.dawproject) from another DAW, brought into the song. daw/DawProject.h writes
    these files; this reads them.

    Plain terms: the file's tracks, folders (summing and VCA), effect tracks and sends, faders, pans,
    mutes and solos with their automation, notes and controller lanes, and audio clips with their
    fades, stretching and warp markers are added after the song's own tracks. A song without clips
    takes the file's tempo, time signatures, markers and master fader too; one with clips keeps its
    own, and the new tracks land on the same bars and beats. What repeats is written out. Plugins
    aren't loaded: tracks with notes play a built-in instrument until another is chosen. What didn't
    come in is said (Placed::warnings).

    It's done in two steps: open() unpacks the file and its audio (any thread; it copies the audio, so
    it can take a while), and place() makes the tracks from it (message thread, quick, inside one
    undo step of the caller's). */
namespace label::dawproject
{

/** Is this a file open() reads (by extension)? */
bool isFile (const juce::File&);

/** The file, unpacked: its song as XML, and its audio in the song's audio folder. */
struct Package
{
    std::shared_ptr<juce::XmlElement> project;
    std::map<juce::String, Project::PreparedImport> audio;  ///< by its path in the file
    std::vector<juce::File> made;                           ///< the files put in the song's folder for it

    /** Deletes the audio again (the song was closed meanwhile, or nothing could be placed). */
    void discard() const;
};

/** Unpacks `file`, its audio into `audioFolder` (inside `bundle`, the song's). A package without a
    project, and why, if it isn't a DAWproject file. `stop`, checked while copying, ends it early. */
Package open (const juce::File& file, const juce::File& audioFolder, const juce::File& bundle,
              juce::AudioFormatManager&, juce::String& error, const std::function<bool()>& stop = {});

struct Placed
{
    juce::Array<te::Track*> tracks;     ///< the new ones, folders included, in order
    juce::StringArray warnings;         ///< what was left out or changed, worth telling the user
};

/** Adds the package's tracks to the song. */
Placed place (Project&, const Package&);

} // namespace label::dawproject
