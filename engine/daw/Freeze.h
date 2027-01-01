#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Freeze (mixing step 8): a track plays an audio file of its own sound in place of its
    instrument, input stage and effects, to save the computer's work; unfreezing brings them back.

    Plain terms: the file is what bounce in place makes (the track's clips through its input trim
    and effects, before its fader and pan: daw/Bounce, Exporter's Settings::track), kept in the
    song's freeze/ folder. While the track is frozen, Tracktion plays the file from where its
    first clip starts, for the whole file so effect tails ring out, into the track's fader, pan,
    sends and meter, which stay live; the frozen plugins are left out of playback and renders
    (patches/tracktion_engine/0005). The track's clips and the plugins' settings stay as they
    were, so unfreezing plays the track live exactly as before.

    While frozen the track's sound can't change: its clips, instrument, voice, input stage and
    effects are locked (Session refuses those edits: lockedMessage). Its fader, pan, sends, mute and
    solo work as usual.

    Saved in project.json as the track's "freeze": { file, start } (see ProjectFormat.h). A song
    whose freeze file is missing opens with that track unfrozen: it plays live, as before. */
namespace label::freeze
{

namespace te = tracktion::engine;

/** Why the track can't be frozen (empty if it can): a bus, a track without clips, or one
    that is frozen already. */
juce::String problemWith (te::AudioTrack&);

bool isFrozen (const te::AudioTrack&);

/** The file a frozen track plays (none if it isn't frozen), and where in the song it starts. */
juce::File fileOf (const te::AudioTrack&);
double startOf (const te::AudioTrack&);

/** The plugins a freeze covers: everything before the track's fader except its sends, meter and
    a bus's return (the instrument or voice, the input stage and the effects). */
juce::Array<te::Plugin*> pluginsCovered (te::AudioTrack&);

/** True for a plugin frozen into its track's freeze file: its state has pluginMark (read by
    Tracktion, patch 0005; project.json leaves it out of the plugin's saved state). */
bool isFrozen (const te::Plugin&);
inline const juce::Identifier pluginMark { "appFrozen" };

/** On a track Label froze by itself, to play its kept sound while a plugin is missing (daw/KeptSound):
    not saved as frozen. */
inline const juce::Identifier standInMark { "labelStandIn" };

/** On a track that rests: Label plays its kept sound to save work, until it is touched (as well as
    standInMark; daw/KeptSound). Never locked, and not shown as frozen. */
inline const juce::Identifier restingMark { "labelResting" };

/** Freezes the track: it plays `file` from startSeconds, and pluginsCovered are left out. In
    whatever undo step is open (um: the edit's). */
void freeze (te::AudioTrack&, const juce::File& file, double startSeconds, juce::UndoManager*);

/** Unfreezes the track: its clips and plugins play live again. The file is left on disk (undo
    may freeze the track again); opening the song removes freeze files no track uses (removeUnused). */
void unfreeze (te::AudioTrack&, juce::UndoManager*);

/** Why an edit to a frozen track's clips, instrument, voice, input stage or effects is refused. */
juce::String lockedMessage (const te::AudioTrack&);

/** The song's freeze folder: freeze/ in its bundle. */
juce::File folderIn (const juce::File& bundle);

/** Moves every frozen track's file reference from oldBundle to newBundle (Save As copies the
    freeze folder along; see Project::saveAs). Not in the undo history. */
void relocate (te::Edit&, const juce::File& oldBundle, const juce::File& newBundle);

/** Points frozen tracks whose file isn't in `bundle` at the copy of it in bundle's freeze folder,
    where there is one. Save As copies the folder and relocates the tracks outside the undo
    history, so undo or redo can bring back a path into the song's old bundle (deleted, for an
    untitled song): call it after each. Not in the undo history. */
void adopt (te::Edit&, const juce::File& bundle);

/** Removes the freeze from a copy of a track's state (a track template: its file belongs to
    this song, and the template has no clips). */
void stripFrom (juce::ValueTree trackState);

/** Deletes the files in `folder` that no track in `edit` plays (left by unfreezing, or by a
    track deleted while frozen). Called when a song opens, when there is no undo history that
    could freeze a track again. */
void removeUnused (te::Edit&, const juce::File& folder);

} // namespace label::freeze
