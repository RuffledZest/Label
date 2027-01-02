# Arranging

How to lay out a song: mark its parts, move whole sections, organise tracks, and edit clips on
the timeline.

## Markers

The **Markers** lane sits above the tempo lane.

- Double-click the lane, or press **M** at the playhead, to add a marker and type its name.
- Click a marker to go there, and drag it to move it (Alt: off the grid). Double-click it or press
  **Enter** to rename it or pick one of nine colours. With a marker selected, **←** and **→** move it a
  grid step and **Delete** removes it.
- **,** and **.** jump to the previous and next marker.

Markers stay on their bars when the tempo changes, are saved with the song, and go into exported
MIDI files.

## Sections

A section is the stretch from a marker to the next one. Open a marker's editor (double-click it or
press Enter) for its section's buttons, or use keys on a selected marker:

- **Duplicate** (**Ctrl+D**) copies the section right after itself.
- **← Move** and **Move →** (**Alt+←** and **Alt+→**) move it before the previous section or after
  the next one.
- **Delete**, in the editor, removes it (the Delete key on a marker removes only the marker).

Every track's clips (take folders too), automation, tempo and time-signature changes and markers
in the section go along. What follows moves to make room or close the gap, and **Ctrl+Z** undoes
it in one step.

## Fit more tracks on the screen

The button left of the zoom buttons sets how tall the tracks are, and so does **Ctrl+Shift+scroll** over them.

- **Small** is one line for each track: its name, record, mute and solo. Volume is in the mixer (**X**).
- **Medium** is the usual size.
- **Large** gives the notes and waveforms the most room.

## Look ahead while it plays

The timeline moves along with the playhead. Scroll or zoom to another part of the song while it plays and
the view stays there, so you can work on the chorus while the verse plays. **Follow**, the button that
appears on the side the playhead went to, or **F**, goes back to it. So does playing again, or clicking
the ruler. The note, take and pitch editors do the same.

## Track order and colour

- Drag a track's header up or down to move it (a line shows where it lands; **Esc** cancels), or
  press **Alt+↑** and **Alt+↓** on its name.
- Click the colour bar on a track's left edge to pick one of eight colours, or to move the track.
- Right-click a track, a clip or the empty space on a track for what can be done with it. Paste
  Here and Add Marker Here work where you clicked (on the grid; hold Alt for exactly there), and Add
  MIDI Clip Here fills the bar you clicked in.
- Right-click the ruler to play from there, loop the bar, add a marker or end the song there.
- Right-click or double-click the empty space below the tracks to import audio or add a track.
- **Delete**, with the track's header clicked last, deletes the track; so do its **×** and **Delete Track**
  in its right-click menu. Label asks first unless the track is empty, and **Ctrl+Z** brings it back.
- **Duplicate Track** (right-click the track, or its colour bar) adds a copy right below it, with
  its clips, takes, instrument, effects, sends and automation. A frozen track's copy isn't frozen,
  and you choose a recording input for it yourself. Folders and buses can't be duplicated yet.
- Rename a clip with a right-click → **Rename**.
- **Mute** a clip with 0 (again to unmute). It stays in place, silent, in exports too.
- **Join Clips** (Ctrl+J) makes one clip of several on a track. MIDI and vocal clips can have space
  between them; audio clips join when they are pieces of one recording that follow each other, with
  the same settings. To make one file of anything else, use **Bounce in Place**.

The mixer and the saved song follow the new order, and each change is one undo step.

## Folder tracks

A folder holds tracks and plays them through its own fader, pan, mute and solo, with its own strip
in the mixer.

- Make one with **+ Track → Folder**, or **New Folder With This Track** in a track's colour-bar
  menu.
- Put tracks in by dragging them onto the folder, with **Alt+↑** and **Alt+↓** (they step into and
  out of folders), or with **Move Into …** and **Take Out of …** in the colour-bar menu.
- The arrow on the folder hides its tracks (they still play), and its lane shows their clips at a
  glance.
- **Unpack Folder** in its colour-bar menu keeps its tracks and removes the folder; the delete
  button on its header deletes the folder with its tracks.
- The automation button (the curve icon; key **A**) on a folder's header opens lanes for its
  volume and pan. They are drawn, not recorded live, and sections carry them along.

Songs with folders need this version of Label to open.

## Track templates

- Save a track's setup with **Save as Track Template…** in its colour-bar menu. A template keeps
  the track's kind, instrument and effects with their settings, volume, pan, name and colour. It
  leaves out clips, take folders, automation, sends and inputs, and solo, mute and the automation
  mode. Folders and buses can't be saved as templates.
- Your templates are listed in **+ Track** as "Template: name"; choosing one adds a copy at the end
  of the song in one undo step.
- **+ Track → Track Templates…**, there once you've saved one, lists them: click one to add it, or
  **Delete…** to remove it (it asks first).

## Moving clips: ripple, nudge and slip

- **Ripple**, in the transport bar: with it on, moving a clip, trimming its end, or deleting or
  cutting it moves what comes after it on that track; pasting and duplicating go in as inserts,
  pushing what comes after later. Other tracks stay put, it's all one undo step, and the switch is
  saved with the song.
- **S** splits the selected clips at the playhead. With nothing selected it splits every clip there,
  on all tracks but frozen ones. It is one undo step either way.
- A sustain pedal still down where a MIDI clip ends comes up there, so its notes don't ring on into the
  next clip. The same goes for a split made while the pedal is down, a loop, a jump and stopping the song.
- **Shift+S** solos the track whose header you clicked last, **Shift+M** mutes it.
- **←** and **→** nudge the selected clips a grid step (Alt: 10 ms).
- **Ctrl+Alt+drag** a clip (not a take folder) to slide its content inside it without moving the
  clip.
- **Alt+drag** moves or resizes a clip without snapping.

## Repeating a clip

Drag the top of a clip's end (where the round arrow shows) to the right: the clip plays again and
again for as long as you drag. Faint lines show where each repeat starts.

- **Ctrl+L**, or **Repeat** in the clip's right-click menu, repeats the selected clips up to the next
  clip on their track, or to where the song's other clips end. Again to stop.
- Edit the notes once and every repeat changes: the piano roll shows one pass, and the playhead goes
  round in it.
- To change one repeat only, choose **Separate Repeats** in the clip's menu: each becomes a clip of
  its own.
- Trimming the end back inside the first pass makes it an ordinary clip again. The lower part of the
  end still makes a clip longer without repeating it.
- Vocal clips, take folders, clips with several takes and clips with warp markers can't repeat.
  Speed, pitch, Reverse and Follow Tempo are set before repeating.

Songs with a clip that repeats need this version of Label to open.

## Fades and clip gain on audio clips

- Drag the handles at an audio clip's top corners to fade it in or out. Pick each fade's curve in
  the clip's **▾** menu: Linear, Convex (fast), Concave (slow) or S-curve. **Remove Fades** takes
  both off.
- Drag the clip's gain badge up or down, or double-click it to type a value; the waveform follows.
  **Reset Gain to 0 dB** is in the same menu.
- **Normalize** sets the gain so the clip's loudest moment reaches -1 dB (change the level in
  **Settings → Editing → Normalize to**). **Reverse** plays the clip backwards.
- Overlapping audio clips on a track crossfade, and every clip's edges get a 5 ms fade so cuts
  never click. Both can be turned off in **Settings → Editing** (Overlaps and Clip edges).

## The range

Drag along the ruler's top strip to make a range (Alt: free of the grid). It sets where looping
and punch recording act.

- Drag the range to move it, or an edge to resize it.
- Click it to turn looping on or off.
- Double-click it, press **Delete** with it selected, or click the **×** that shows when you hover
  a range wide enough for it, to remove it. Making, moving, resizing and removing a range are undo steps.

## Writing notes to fit the song

In the piano roll's bar (double-click a MIDI clip):

- The two lists set the song's **key**: a root and a scale (Chromatic: no key). Rows outside it are
  dark and the root's rows are tinted. It is the same key the pitch view of an audio clip tunes to,
  and it is saved with the song.
- **Keep in key** puts new notes on the key's nearest note, and moves notes along the key when you
  drag them or press the up and down arrows: C E G becomes D F A. Shift with an arrow still moves a
  whole octave. Notes already outside the key stay until you move them.
- **Other notes** shows what the other clips play at the same time, faintly and in their tracks'
  colours, so a melody can follow the chords. Drum kits are left out.
- **Chord** makes each click write a whole chord. With a key set, **Triad in key** picks the chord that
  belongs on that note: in C major, D gives D minor. **One note** goes back.

**Right-click a note** for what it, or all the selected notes, can become:

- **Legato** makes each note last until the next one starts. **Chop** cuts long notes into grid steps.
- **Make Chords** builds the chord chosen in the bar on each note, and **Strum Chords** starts a
  chord's notes one after another, lowest first.
- **Humanize** shifts timing and loudness a little, as if played by hand. Choose it again for more.
  Notes of the same pitch stay in their order and don't run into each other: a selected note that would
  is shortened, and notes that aren't selected stay as they are.
- **Reverse Order**, **Join Notes**, **Louder** and **Quieter** do what they say.

Each is one undo step. A choice that would change nothing is greyed out.

## Go back to an earlier version

Each save keeps the one before it. **File → Earlier Versions…** lists them by day and time: click one to
open the song as it was then. The saved song stays as it is until you save.

**Listen** plays a version without opening it: 20 seconds from the playhead. **Now** is the song as it is. Press
Listen on another one while it plays and it goes on from the same place. All are made equally loud, so
you compare the music and not the volume.

To keep a version under its own name and go on in a new one, choose **File → Save New Version**.

## Keep notes on the song

Recordings you deleted and sounds you replaced stay in the song's folder. **File → Remove Unused Audio…** lists
the ones nothing plays any more and moves them to your computer's bin.

To send a song to somebody, choose **File → Export Song as ZIP…**: one file with the song and all its audio.
They open it with **File → Open Song from ZIP…**, or drop it on Label's window, and the song is unpacked beside
it. Voices and plugins can't be sent along; a note in the ZIP lists the ones the song needs.

**File → Song Notes…** is a page for ideas, chords or what's left to mix, saved with the song.

## When an audio file is missing

A song keeps its audio in its own folder. If a file there was moved, renamed or deleted, its clips say
so and the status bar shows **Find Missing Audio…**. **Look in a Folder…** searches a folder, and those in
it, for all of them by name; **Choose…** takes one file, which may have another name now. What's found
is copied back into the song. The sounds of drum pads and samplers are looked for too.
