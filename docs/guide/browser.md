# The browser

How to find files, instruments and effects, listen to audio files, and add them to the song.

## Open it

Press **B**, or the browser button at the left of the transport bar. The browser opens on the left
of the window; the assistant stays on the right, so both can be open. Press **B** again, or the
panel's close button, to close it.

It has three tabs: **Files**, **Instruments** and **Effects**. With a tab focused, **←** and
**→** move between them. The tab and folder you left it on, and the folders you added, are kept in
Label's settings, not in the song.

## Files

Files starts with your Music, Documents, Desktop and Downloads folders. Click a folder to open it
and see what Label can use in it: audio, MIDI, UST, USTX and DAWproject files, and Label songs. Each file shows
its size; a song says **Song**.

- **Add Folder…**, below the list of folders, puts another folder on it. Its **×** button, or
  **Delete**, takes it off the list; the folder itself stays where it is.
- **Up one folder** (**←**) goes to the folder above; from a folder on the list it goes back to
  the list.
- A folder is read again when Label's window comes back to the front, so files saved meanwhile
  show up. A folder with more than 5,000 folders and usable files lists only the first 5,000
  found, and says so.

## Listen to audio files

Choose an audio file and it plays, alongside whatever the song is playing. Untick **Play when
chosen** to only play a file when you press the play button at the bottom (**Listen to the chosen
file**); press it again to stop. A preview plays at most the file's first minute, and stops when
recording starts.

Besides WAV, AIFF, FLAC, MP3 and OGG, that includes a phone's recordings (M4A, AAC, 3GP) and the sound
of videos (MP4, MOV). A song keeps a WAV of those, so it plays on every computer. Linux can't open them:
convert them to WAV or MP3 first.

## Instruments and effects

**Instruments** and **Effects** list Label's own first, then your installed plugins, grouped by
maker. Plugins without a maker are under **Other**.

Label's own instruments start with the few that every menu has, then its library by group: keys,
basses, leads, pads, plucks and mallets, strings and winds, bells, drum kits and
[Japanese instruments](synth.md#japanese-instruments). With one chosen, **New Track**
adds a track that plays it. **Use on (track)** gives its sound to the current instrument track
instead: the clips, effects and mix stay, and Undo brings the old sound back. **Change Sound…** in a
track's menu opens this list.

## Search

Type in the search box to narrow the list: every word you type must be in the name (for a
plugin, its name or its maker's), in any order. In Files it searches the open folder, or the
list of folders. **↓** moves from the search box into the list, and **Escape** clears the search.

## Add to the song

Drag a row onto the timeline:

- An audio file lands at the time and on the track under the pointer, on the grid. Hold **Alt**
  as you drop to place it exactly. Dropped below the last track, it makes a new track.
- A MIDI, UST, USTX or DAWproject file becomes new tracks, as with **File → Import…** (Ctrl+I).
- An effect goes on the track you drop it on; dropped below the last track, it isn't added.
- An instrument makes a new instrument track, wherever you drop it.
- A Label song opens.

Or choose a row and press **Enter**, or double-click it:

- An audio file goes in at the playhead: on the current track if that is an audio track,
  otherwise on a new track.
- A MIDI, UST, USTX or DAWproject file becomes new tracks.
- An effect goes on the current track (select a track first).
- An instrument makes a new instrument track.
- A Label song opens.

## Keys in the list

| Key | Does |
| --- | --- |
| **↑** **↓**, **Home** **End** | Move through the list (headings are passed over) |
| **→** or **Enter** on a folder | Open it |
| **←** or **Backspace** | Up one folder |
| **Enter** on a file, instrument or effect | Add it, as above |
| **Delete** on an added folder | Take it off the list |

While the list has focus, these keys act on the list only, not on the song's clips or an open
editor.
