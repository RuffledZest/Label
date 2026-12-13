// Every keyboard and mouse shortcut, for the shortcut sheet (? or F1). The keys themselves are
// handled where they act: App.tsx (useShortcuts), the piano roll, the automation lanes, the ruler.
// When you add or change one there, change it here too (tests/ui/shortcuts.test.ts checks that
// the sheet lists every key App.tsx handles).

export type Shortcut = { keys: string; what: string };
export type ShortcutGroup = { title: string; items: Shortcut[] };

export const shortcutGroups: ShortcutGroup[] = [
  {
    title: "Playing and recording",
    items: [
      { keys: "Space", what: "Play or stop" },
      { keys: "Home / Enter", what: "Go to the start" },
      { keys: "R", what: "Record into armed tracks (and the selected instrument track)" },
      { keys: "Shift+R", what: "Capture MIDI: what you just played, without recording, becomes a clip" },
      { keys: "L", what: "Loop on or off" },
      { keys: "K", what: "Metronome on or off" },
      { keys: "Ctrl+K", what: "Musical typing: the keys A–K play the selected (or armed) instrument or vocal track (Z/X octave, C/V velocity, Tab sustain)" },
    ],
  },
  {
    title: "Song",
    items: [
      { keys: "Ctrl+N", what: "New song" },
      { keys: "Ctrl+O", what: "Open a song" },
      { keys: "Ctrl+S", what: "Save" },
      { keys: "Ctrl+Shift+S", what: "Save as" },
      { keys: "Ctrl+I", what: "Import audio, MIDI, UST or USTX" },
      { keys: "Ctrl+E", what: "Export" },
      { keys: "Ctrl+Z", what: "Undo" },
      { keys: "Ctrl+Shift+Z / Ctrl+Y", what: "Redo" },
      { keys: "Ctrl+Alt+Z", what: "Undo history: every step by name; click one to go back (or forward) to it" },
      { keys: "Ctrl+,", what: "Audio Settings" },
    ],
  },
  {
    title: "Timeline",
    items: [
      { keys: "Click / Ctrl+click / Shift+click", what: "Select a clip / add to the selection" },
      { keys: "Drag on empty space", what: "Select clips in a box" },
      { keys: "Ctrl+A", what: "Select all clips" },
      { keys: "Escape", what: "Select nothing" },
      { keys: "S", what: "Split the selected clips at the playhead" },
      { keys: "Ctrl+C / Ctrl+X / Ctrl+V", what: "Copy / cut / paste (at the playhead)" },
      { keys: "Ctrl+D", what: "Duplicate the selected clips" },
      { keys: "Delete", what: "Delete the selected clips" },
      { keys: "Alt+drag", what: "Move or resize without snapping" },
      { keys: "← / →", what: "Nudge the selected clips a grid step (Alt: 10 ms)" },
      { keys: "Ctrl+Alt+drag a clip", what: "Slip: slide its content inside it" },
      { keys: "Double-click a track", what: "Add a clip (instrument and vocal tracks)" },
      { keys: "Z", what: "Show the whole song" },
      { keys: "M", what: "Add a marker at the playhead (then type its name)" },
      { keys: ", / .", what: "Go to the previous / next marker" },
      { keys: "Ctrl+scroll", what: "Zoom" },
    ],
  },
  {
    title: "Windows and panels",
    items: [
      { keys: "X", what: "Mixer" },
      { keys: "A", what: "Show or hide automation lanes" },
      { keys: "? / F1", what: "This list" },
    ],
  },
  {
    title: "Piano roll and Vocal Editor",
    items: [
      { keys: "Click / drag", what: "Add a note / move notes" },
      { keys: "Drag an edge", what: "Change a note's length" },
      { keys: "↑ / ↓", what: "Move the selected notes a semitone (Shift: an octave)" },
      { keys: "Q", what: "Quantize the selected notes (or all); ▾ beside Quantize sets strength and swing" },
      { keys: "Ctrl+C / Ctrl+X / Ctrl+V", what: "Copy / cut / paste notes (at the playhead in the clip, else after the copied ones)" },
      { keys: "Ctrl+D", what: "Duplicate the selected notes right after them" },
      { keys: "S", what: "Split the selected notes at the playhead" },
      { keys: "J", what: "Join the selected notes of each pitch into one" },
      { keys: "Ctrl+A", what: "Select all notes" },
      { keys: "Delete", what: "Delete the selected notes" },
      { keys: "Escape", what: "Select nothing, then close the editor" },
      { keys: "N / P", what: "Notes / pitch pen (vocal tracks)" },
      { keys: "Double-click a note", what: "Type its lyric (Tab / Shift+Tab: next / previous note)" },
    ],
  },
  {
    title: "Ruler, automation and sliders",
    items: [
      { keys: "Drag the ruler's top strip", what: "Make a range (loop or punch)" },
      { keys: "Delete", what: "Remove the selected range or automation point" },
      { keys: "← / →", what: "Move the song's end marker" },
      { keys: "Click / drag a marker", what: "Go to it / move it (Alt: off the grid)" },
      { keys: "Double-click a marker or Enter", what: "Rename it or pick its colour" },
      { keys: "Delete / ← / →", what: "Remove the selected marker / move it a grid step" },
      { keys: "Ctrl+D on a marker", what: "Duplicate its section (to the next marker), every track, tempo and automation" },
      { keys: "Alt+← / Alt+→ on a marker", what: "Move its section before the previous one / after the next one" },
      { keys: "Drag a track's header", what: "Move the track (the mixer follows; Escape cancels)" },
      { keys: "Alt+↑ / Alt+↓ on a track's name", what: "Move the track up / down" },
      { keys: "Click a track's colour bar", what: "Pick its colour, or move it" },
      { keys: "↑ / ↓", what: "Nudge the selected automation point (Shift: more)" },
      { keys: "Double-click a fader or knob", what: "Back to its default" },
    ],
  },
];
