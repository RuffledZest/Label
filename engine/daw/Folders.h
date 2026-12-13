#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Folder tracks (arranging step 4b).

    A folder is Tracktion's submix folder track: the tracks in it play through its own volume and
    pan (and mute and solo) on their way to the master, so it works like a bus that its tracks feed
    directly. It holds no clips. Folders go one level deep: a folder holds audio, instrument and
    vocal tracks, never another folder or a bus.

    Whether a folder is collapsed (its tracks hidden in the arrange view) is saved with the song,
    but isn't an undo step, like which automation lanes are open.
*/
namespace label::folders
{

namespace te = tracktion::engine;

/** A new, empty folder at the insertion point. */
te::FolderTrack* create (te::Edit&, const juce::String& name, juce::Colour, te::TrackInsertPoint);

/** The folder's name. Label keeps it itself: Tracktion clears names like "Folder 2" (and then
    shows "Submix 2"), at a moment of its choosing. */
juce::String nameOf (const te::FolderTrack&);
void setName (te::FolderTrack&, const juce::String&, juce::UndoManager*);

/** "Folder N", the lowest N no folder in the song is named with. */
juce::String nextName (const te::Edit&);

/** The folder a track is in, or null at the top level. */
te::FolderTrack* folderOf (const te::Track&);

/** A folder's tracks, top to bottom. */
juce::Array<te::Track*> tracksIn (const te::FolderTrack&);

/** The folder's fader (null only while Tracktion is still setting the folder up). */
te::VolumeAndPanPlugin* volumeOf (const te::FolderTrack&);

bool isCollapsed (const te::FolderTrack&);
void setCollapsed (te::FolderTrack&, bool);

/** Moves the folder's tracks out to where it is (in order), then removes it. One undo step when
    called inside one. */
void unpack (te::Edit&, te::FolderTrack&);

/** Every folder and audio track (bus or not) in the order the arrange view shows them: a folder,
    then its tracks, then what follows. */
juce::Array<te::Track*> tracksInOrder (const te::Edit&);

} // namespace label::folders
