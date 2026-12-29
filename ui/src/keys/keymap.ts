// The keyboard commands (arranging step 7c): each command's name, group and default keys, and the
// user's changes on top (Settings → Shortcuts). App.tsx's handler acts on the app-wide ones, the
// piano roll's on its own (scope "pianoRoll"); the menus and the shortcut sheet show them. Keys
// that only work in one other place (a focused marker or track, the timeline's mouse) and the
// arrow keys stay where they act, listed in help/shortcuts.ts.

/** A key with its modifiers, as shown and stored: "Space", "R", "Shift+R", "Ctrl+Shift+Z", "?". */
export type Chord = string;

const PIANO_ROLL = "Piano roll and Vocal Editor";

export const keyCommands = [
  // Playing and recording
  { id: "togglePlay", group: "Playing and recording", label: "Play or stop", keys: ["Space"] },
  { id: "goToStart", group: "Playing and recording", label: "Go to the start", keys: ["Home", "Enter"] },
  { id: "record", group: "Playing and recording", label: "Record into armed tracks", keys: ["R"] },
  { id: "captureMidi", group: "Playing and recording", label: "Capture MIDI (what you just played becomes a clip)", keys: ["Shift+R"] },
  { id: "toggleLoop", group: "Playing and recording", label: "Loop on or off", keys: ["L"] },
  { id: "toggleMetronome", group: "Playing and recording", label: "Metronome on or off", keys: ["K"] },
  { id: "tapTempo", group: "Playing and recording", label: "Tap the tempo, in time with the music", keys: ["T"] },
  { id: "musicalTyping", group: "Playing and recording", label: "Musical typing", keys: ["Ctrl+K"] },
  // Song
  { id: "newSong", group: "Song", label: "New song", keys: ["Ctrl+N"] },
  { id: "open", group: "Song", label: "Open a song", keys: ["Ctrl+O"] },
  { id: "save", group: "Song", label: "Save", keys: ["Ctrl+S"] },
  { id: "saveAs", group: "Song", label: "Save as", keys: ["Ctrl+Shift+S"] },
  { id: "saveVersion", group: "Song", label: "Save a new version (the one before stays as it was)", keys: ["Ctrl+Alt+S"] },
  { id: "importAudio", group: "Song", label: "Import audio, MIDI, UST, USTX or DAWproject", keys: ["Ctrl+I"] },
  { id: "exportSong", group: "Song", label: "Export", keys: ["Ctrl+E"] },
  { id: "undo", group: "Song", label: "Undo", keys: ["Ctrl+Z"], repeats: true },
  { id: "redo", group: "Song", label: "Redo", keys: ["Ctrl+Shift+Z", "Ctrl+Y"], repeats: true },
  { id: "history", group: "Song", label: "Undo history", keys: ["Ctrl+Alt+Z"] },
  { id: "audioSettings", group: "Song", label: "Settings", keys: ["Ctrl+,"] },
  // Timeline
  { id: "selectAll", group: "Timeline", label: "Select all clips", keys: ["Ctrl+A"], editsClips: true },
  { id: "deselect", group: "Timeline", label: "Select nothing", keys: ["Escape"] },
  { id: "split", group: "Timeline", label: "Split the selected clips at the playhead (all there, with none selected)", keys: ["S"], editsClips: true },
  { id: "cut", group: "Timeline", label: "Cut", keys: ["Ctrl+X"], needsSelection: true, editsClips: true },
  { id: "copy", group: "Timeline", label: "Copy", keys: ["Ctrl+C"], needsSelection: true, editsClips: true },
  { id: "paste", group: "Timeline", label: "Paste (at the playhead)", keys: ["Ctrl+V"], editsClips: true },
  { id: "duplicate", group: "Timeline", label: "Duplicate the selected clips", keys: ["Ctrl+D"], needsSelection: true, editsClips: true },
  { id: "muteClips", group: "Timeline", label: "Mute or unmute the selected clips", keys: ["0"], needsSelection: true, editsClips: true },
  { id: "repeatClips", group: "Timeline", label: "Repeat the selected clips, or stop", keys: ["Ctrl+L"], needsSelection: true, editsClips: true },
  { id: "joinClips", group: "Timeline", label: "Join the selected clips into one", keys: ["Ctrl+J"], needsSelection: true, editsClips: true },
  { id: "deleteClip", group: "Timeline", label: "Delete the selected clips", keys: ["Delete", "Backspace"], needsSelection: true, editsClips: true, repeats: true },
  { id: "muteTrack", group: "Timeline", label: "Mute or unmute the current track", keys: ["Shift+M"] },
  { id: "soloTrack", group: "Timeline", label: "Solo the current track, or stop", keys: ["Shift+S"] },
  { id: "zoomToFit", group: "Timeline", label: "Show the whole song", keys: ["Z"] },
  { id: "followPlayhead", group: "Timeline", label: "Follow the playhead again (after scrolling away)", keys: ["F"] },
  { id: "addMarker", group: "Timeline", label: "Add a marker at the playhead", keys: ["M"] },
  { id: "previousMarker", group: "Timeline", label: "Go to the previous marker", keys: [","] },
  { id: "nextMarker", group: "Timeline", label: "Go to the next marker", keys: ["."] },
  // Windows and panels
  { id: "toggleMixer", group: "Windows and panels", label: "Mixer", keys: ["X"] },
  { id: "toggleEffects", group: "Windows and panels", label: "Effects of the current track", keys: ["D"] },
  { id: "toggleBrowser", group: "Windows and panels", label: "Browser (files, instruments, effects)", keys: ["B"] },
  { id: "toggleAutomation", group: "Windows and panels", label: "Show or hide automation lanes", keys: ["A"] },
  { id: "findCommand", group: "Windows and panels", label: "Find a command", keys: ["Ctrl+Shift+P"] },
  { id: "shortcuts", group: "Windows and panels", label: "Keyboard shortcuts", keys: ["?", "F1"] },
  { id: "uiLarger", group: "Windows and panels", label: "Make everything larger", keys: ["Ctrl+=", "Ctrl++"] },
  { id: "uiSmaller", group: "Windows and panels", label: "Make everything smaller", keys: ["Ctrl+-"] },
  { id: "uiNormal", group: "Windows and panels", label: "Everything at its normal size", keys: ["Ctrl+0"] },
  // The piano roll and Vocal Editor (their keys act on notes while one is open)
  { id: "notesSelectAll", group: PIANO_ROLL, label: "Select all notes", keys: ["Ctrl+A"], scope: "pianoRoll" },
  { id: "notesCopy", group: PIANO_ROLL, label: "Copy notes", keys: ["Ctrl+C"], scope: "pianoRoll" },
  { id: "notesCut", group: PIANO_ROLL, label: "Cut notes", keys: ["Ctrl+X"], scope: "pianoRoll" },
  { id: "notesPaste", group: PIANO_ROLL, label: "Paste notes (at the playhead in the clip, else after the copied ones)", keys: ["Ctrl+V"], scope: "pianoRoll" },
  { id: "notesDuplicate", group: PIANO_ROLL, label: "Duplicate the selected notes right after them", keys: ["Ctrl+D"], scope: "pianoRoll" },
  { id: "notesDelete", group: PIANO_ROLL, label: "Delete the selected notes", keys: ["Delete", "Backspace"], scope: "pianoRoll", repeats: true },
  { id: "notesSplit", group: PIANO_ROLL, label: "Split the selected notes at the playhead", keys: ["S"], scope: "pianoRoll" },
  { id: "notesJoin", group: PIANO_ROLL, label: "Join the selected notes of each pitch into one", keys: ["J"], scope: "pianoRoll" },
  { id: "notesQuantize", group: PIANO_ROLL, label: "Quantize the selected notes (or all)", keys: ["Q"], scope: "pianoRoll" },
  { id: "toolNotes", group: PIANO_ROLL, label: "Notes tool (Vocal Editor)", keys: ["N"], scope: "pianoRoll" },
  { id: "toolPitch", group: PIANO_ROLL, label: "Pitch pen (Vocal Editor)", keys: ["P"], scope: "pianoRoll" },
] as const satisfies readonly KeyCommandSpec[];

type KeyCommandSpec = {
  id: string;
  group: string;
  label: string;
  /** The default keys, the first one shown in menus. */
  keys: readonly Chord[];
  /** Only acts with clips selected (otherwise the key does nothing). */
  needsSelection?: boolean;
  /** Selects or edits clips: does nothing while a piano roll or Vocal Editor is open, whose own
   *  keys act on notes there. (It catches these commands' default keys first; a key the user moved
   *  one of them to would otherwise reach the clip being edited.) The Takes editor has no such keys:
   *  clip keys act on the arrangement's selection there, whichever keys they are on. */
  editsClips?: boolean;
  /** Repeats while the key is held (undo, delete); others act once per press. */
  repeats?: boolean;
  /** Where it acts: everywhere (the default), or only in the piano roll and Vocal Editor. */
  scope?: Scope;
};

/** Where a command acts. In the piano roll both act, except app-wide commands that edit clips. */
export type Scope = "app" | "pianoRoll";
const scopeOf = (c: KeyCommandSpec): Scope => c.scope ?? "app";

export type CommandId = (typeof keyCommands)[number]["id"];
/** The commands App.tsx's handler acts on (the piano roll's act in its own). */
export type AppCommandId = Exclude<(typeof keyCommands)[number], { scope: "pianoRoll" }>["id"];
export type KeyCommand = KeyCommandSpec & { id: CommandId };

/** The user's changes: a command's keys instead of its defaults ([] = no key). */
export type KeyOverrides = Partial<Record<CommandId, Chord[]>>;

export const commandById = (id: CommandId): KeyCommand => keyCommands.find((c) => c.id === id)!;

/** A command's keys now (the user's, or its defaults). */
export function keysFor(id: CommandId, overrides: KeyOverrides): Chord[] {
  return [...(overrides[id] ?? commandById(id).keys)];
}

/** Which command a chord runs where `scope`'s handler listens, with the user's changes. */
export function resolve(chord: Chord, overrides: KeyOverrides, scope: Scope = "app"): CommandId | null {
  for (const c of keyCommands) if (scopeOf(c) === scope && keysFor(c.id, overrides).includes(chord)) return c.id;
  return null;
}

/** Which of the piano roll's commands a chord runs. Shift held with a key (S while Shift-clicking notes,
    Ctrl+Shift+V) acts as the key without it, unless Shift+that key is a command here, or an app-wide
    one that acts while the notes are open (Shift+S, solo). */
export function resolveInNotes(chord: Chord, overrides: KeyOverrides): CommandId | null {
  const own = resolve(chord, overrides, "pianoRoll");
  if (own || !chord.includes("Shift+")) return own;
  const app = resolve(chord, overrides);
  const editsClips = app && (commandById(app) as KeyCommandSpec).editsClips;
  return app && !editsClips ? null : resolve(chord.replace("Shift+", ""), overrides, "pianoRoll");
}

/** Can a and b act at the same moment (so a key can't be both's)? App-wide ones always can; the
    piano roll's with each other, and with app-wide ones that still act while it's open (play,
    undo, ...: not those that edit clips, which wait while it's open). */
function sharePlace(a: KeyCommandSpec, b: KeyCommandSpec): boolean {
  if (scopeOf(a) === scopeOf(b)) return true;
  const app = scopeOf(a) === "app" ? a : b;
  return !app.editsClips;
}

/** The commands that also act from a plugin's own window, for keys the plugin leaves alone. Not those
    that change clips or tracks, which aren't what one is looking at there. */
export const fromPluginWindows: readonly CommandId[] = ["togglePlay", "goToStart", "save", "saveVersion", "undo", "redo"];

const named: Record<string, string> = {
  " ": "Space", Delete: "Delete", Backspace: "Backspace", Home: "Home", End: "End", Enter: "Enter", Escape: "Escape",
  Tab: "Tab", Insert: "Insert", PageUp: "PageUp", PageDown: "PageDown",
};

/**
 * A key press as a chord, or null for one that can't be a shortcut (a modifier on its own, an
 * arrow key: arrows move things where they act). Letters are upper case; Shift counts for letters
 * and named keys, not for punctuation, whose character already shows it ("?" is Shift+/).
 */
export function chordOf(e: { key: string; ctrlKey: boolean; metaKey: boolean; altKey: boolean; shiftKey: boolean }): Chord | null {
  let key: string;
  let shiftCounts = true;
  if (named[e.key]) key = named[e.key];
  else if (/^F([1-9]|1[0-2])$/.test(e.key)) key = e.key;
  else if (e.key.length === 1 && /[a-z]/i.test(e.key)) key = e.key.toUpperCase();
  else if (e.key.length === 1 && e.key.trim()) {
    key = e.key;
    shiftCounts = false;
  } else return null;

  const mods = [e.ctrlKey || e.metaKey ? "Ctrl" : "", e.altKey ? "Alt" : "", e.shiftKey && shiftCounts ? "Shift" : ""].filter(Boolean);
  return [...mods, key].join("+");
}

/** The commands already using `chord` that act where `id` does (not `id` itself). */
export function conflictsOf(chord: Chord, id: CommandId, overrides: KeyOverrides): CommandId[] {
  const self = commandById(id);
  return keyCommands.filter((c) => c.id !== id && sharePlace(self, c) && keysFor(c.id, overrides).includes(chord)).map((c) => c.id);
}

/** Another command already using `chord` where `id` acts, if any. */
export function conflictOf(chord: Chord, id: CommandId, overrides: KeyOverrides): CommandId | null {
  return conflictsOf(chord, id, overrides)[0] ?? null;
}

/** Gives `id` the single key `chord`, taking it from the commands that had it where `id` acts. Returns the new overrides. */
export function assign(chord: Chord, id: CommandId, overrides: KeyOverrides): KeyOverrides {
  const next: KeyOverrides = { ...overrides };
  for (const other of conflictsOf(chord, id, overrides)) next[other] = keysFor(other, overrides).filter((k) => k !== chord);
  next[id] = [chord];
  return normalise(next);
}

/** Back to the defaults for one command (it may take back a key another command was given). */
export function reset(id: CommandId, overrides: KeyOverrides): KeyOverrides {
  const next: KeyOverrides = { ...overrides };
  delete next[id];
  for (const chord of commandById(id).keys)
    for (const other of conflictsOf(chord, id, next)) next[other] = keysFor(other, next).filter((k) => k !== chord);
  return normalise(next);
}

/** Drops overrides that equal the defaults, so "changed" means changed. */
function normalise(overrides: KeyOverrides): KeyOverrides {
  const out: KeyOverrides = {};
  for (const c of keyCommands) {
    const keys = overrides[c.id];
    if (keys && keys.join("|") !== c.keys.join("|")) out[c.id] = keys;
  }
  return out;
}

/** Overrides read back from storage: unknown commands and bad keys are dropped. A command's
    default key that the user gave another command before this command existed (N for the mixer,
    before the piano roll's keys could change) stays with the user's choice. */
export function parseOverrides(value: unknown): KeyOverrides {
  const out: KeyOverrides = {};
  if (!value || typeof value !== "object") return out;
  for (const c of keyCommands) {
    const keys = (value as Record<string, unknown>)[c.id];
    if (Array.isArray(keys) && keys.every((k) => typeof k === "string" && k.length > 0)) out[c.id] = keys as Chord[];
  }
  for (const c of keyCommands) {
    if (out[c.id]) continue;
    const kept = c.keys.filter((k) => !conflictsOf(k, c.id, out).some((other) => out[other]?.includes(k)));
    if (kept.length !== c.keys.length) out[c.id] = kept;
  }
  return normalise(out);
}

/** How a chord reads in menus and on the sheet (the same text, kept in one place). */
export const showChord = (chord: Chord) => chord;
