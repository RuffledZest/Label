#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Folder tracks (arranging step 4b).

    A folder is Tracktion's submix folder track: the tracks in it play through its own volume and
    pan (and mute and solo) on their way to the master, so it works like a bus that its tracks feed
    directly. It holds no clips. Folders go one level deep: a folder holds audio, instrument and
    vocal tracks, never another folder or a bus.

    Whether a folder is collapsed (its tracks hidden in the arrange view) is saved with the song,
    but isn't an undo step, like which automation lanes are open.

    A folder can be a VCA instead (mixing step 4): then its tracks don't sum through it but play
    straight to where they go, and its fader moves each of their faders by the same amount (as a
    VCA group on a console: 3 dB down on the VCA is each track's fader 3 dB further down, so
    their post-fader sends follow too). It has no pan and no meter of its own (no sound goes
    through it); mute and solo act on its tracks as for any folder. In Tracktion terms: a folder
    holding a VCAPlugin and no volume plugin, which the tracks' own volume plugins read. (Tracktion
    added a VCA's level as a fader-position offset, which took a quiet track far further down
    than the VCA said, to silence: patches/tracktion_engine/0003 adds it in dB.)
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

/** The folder's fader and pan when it sums its tracks (null for a VCA folder, and while Tracktion
    is still setting the folder up). */
te::VolumeAndPanPlugin* volumeOf (const te::FolderTrack&);

/** The VCA fader of a VCA folder (null for a summing folder). */
te::VCAPlugin* vcaOf (const te::FolderTrack&);
bool isVca (const te::FolderTrack&);

/** The folder's fader, whichever kind it is (the VCA's or the summing fader's): a fader position,
    0..1, as Tracktion's volume parameters are. Null only while Tracktion sets the folder up. */
te::AutomatableParameter* faderOf (const te::FolderTrack&);

/** The folder's fader in dB, whichever kind. */
float volumeDbOf (const te::FolderTrack&);

/** Makes the folder a VCA (on) or a summing folder (off), keeping its fader's level and volume
    automation. Going to VCA drops its pan and pan automation (a VCA has none); undo brings them
    back. Nothing happens if it already is that kind. */
void setVca (te::FolderTrack&, bool on, juce::UndoManager*);

bool isCollapsed (const te::FolderTrack&);
void setCollapsed (te::FolderTrack&, bool);

/** Moves the folder's tracks out to where it is (in order), then removes it. One undo step when
    called inside one. */
void unpack (te::Edit&, te::FolderTrack&);

/** Every folder and audio track (bus or not) in the order the arrange view shows them: a folder,
    then its tracks, then what follows. */
juce::Array<te::Track*> tracksInOrder (const te::Edit&);

} // namespace label::folders
