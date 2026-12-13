// The shortcut sheet (? or F1). App-wide commands come from keys/keymap.ts with the user's changes
// (Settings → Shortcuts); the rest are keys and gestures that act in one place (the timeline's
// mouse, the piano roll, a focused marker or track), handled where they act and listed here.
// When you add or change one of those, change it here too.
import { keyCommands, keysFor, type KeyOverrides } from "../keys/keymap.ts";

export type Shortcut = { keys: string; what: string };
export type ShortcutGroup = { title: string; items: Shortcut[] };

/** Keys and gestures that act in one place, by the group they're shown in. */
export const placeShortcuts: ShortcutGroup[] = [
  {
    title: "Playing and recording",
    items: [{ keys: "Z / X, C / V, Tab", what: "While musical typing is on: octave, velocity, sustain (A–K play notes)" }],
  },
  {
    title: "Timeline",
    items: [
      { keys: "Click / Ctrl+click / Shift+click", what: "Select a clip / add to the selection" },
      { keys: "Drag on empty space", what: "Select clips in a box" },
      { keys: "Alt+drag", what: "Move or resize without snapping" },
      { keys: "← / →", what: "Nudge the selected clips a grid step (Alt: 10 ms)" },
      { keys: "Ctrl+Alt+drag a clip", what: "Slip: slide its content inside it" },
      { keys: "Double-click a track", what: "Add a clip (instrument and vocal tracks)" },
      { keys: "Ctrl+scroll", what: "Zoom" },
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

/** The whole sheet: each group's commands with their keys now, then that group's place-specific keys. */
export function shortcutGroups(overrides: KeyOverrides = {}): ShortcutGroup[] {
  const groups: ShortcutGroup[] = [];
  for (const command of keyCommands) {
    const keys = keysFor(command.id, overrides);
    let group = groups.find((g) => g.title === command.group);
    if (!group) groups.push((group = { title: command.group, items: [] }));
    group.items.push({ keys: keys.length ? keys.join(" / ") : "No key", what: command.label });
  }
  for (const place of placeShortcuts) {
    const group = groups.find((g) => g.title === place.title);
    if (group) group.items.push(...place.items);
    else groups.push({ title: place.title, items: [...place.items] });
  }
  return groups;
}

