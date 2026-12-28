// What the keys did: a short message as one acts (KeyMessage.tsx), and the list of them since Label
// started (Edit → Undo History…, Keys). The list is only in memory: it goes when Label closes.
import type { Chord, CommandId } from "./keymap";

export type KeyUse = {
  /** Counts up with every press, so a message shows again when the same key does the same thing. */
  n: number;
  chord: Chord;
  /** What it did, or why it did nothing, in the interface's language. */
  text: string;
  /** When (Date.now()), the last time if it came several times in a row. */
  at: number;
  /** How many times in a row (a held Undo). */
  times: number;
  /** Shown as a message too. */
  shown: boolean;
};

/** The oldest go once there are this many. */
export const KEPT = 200;

/** Keys whose effect is easy to miss, or that change the song: these get a message. The others open a
    panel or a window, move the playhead or the view, or say it themselves: those are only in the list. */
const SHOWN: ReadonlySet<CommandId> = new Set<CommandId>([
  "toggleLoop", "toggleMetronome", "muteTrack", "soloTrack", "undo", "redo", "save",
  "split", "cut", "copy", "paste", "duplicate", "muteClips", "repeatClips", "joinClips", "deleteClip",
  "notesCopy", "notesCut", "notesPaste", "notesDuplicate", "notesDelete", "notesSplit", "notesJoin", "notesQuantize",
  "toolNotes", "toolPitch",
]);

let uses: readonly KeyUse[] = [];
let count = 0;
const listeners = new Set<() => void>();
const changed = () => listeners.forEach((l) => l());

export const keyUses = {
  subscribe(listener: () => void) {
    listeners.add(listener);
    return () => void listeners.delete(listener);
  },
  /** Oldest first. */
  current: () => uses,
};

// Label's own messages (App.tsx's notice): when a key makes one appear, it says what happened better.
let notices = 0;
let lastNotice = "";
export function noticed(message: string) {
  notices++;
  lastNotice = message;
}

/** Notes what a key did, or why it did nothing. `shown` false: only in the list. */
export function noteKey(id: CommandId, chord: Chord, text: string, shown = true) {
  const last = uses.at(-1);
  const use = { n: ++count, chord, text, at: Date.now(), shown: shown && SHOWN.has(id) };
  const again = last && last.chord === chord && last.text === text;
  uses = again ? [...uses.slice(0, -1), { ...use, times: last.times + 1 }] : [...uses, { ...use, times: 1 }].slice(-KEPT);
  changed();
}

/** Runs what a key does, then notes it as `text`. If Label showed a message of its own meanwhile (it
    couldn't, or it says more), that is noted instead and no second message appears. The same for a
    file window that was closed without choosing: `cancelled` is noted. */
export async function actOnKey(id: CommandId, chord: Chord, text: string, act: () => unknown, cancelled = "") {
  const before = notices;
  const reply = await act();
  const stopped = typeof reply === "object" && reply !== null && (reply as { cancelled?: boolean }).cancelled === true;
  if (notices !== before) noteKey(id, chord, lastNotice, false);
  else if (stopped) noteKey(id, chord, cancelled, false);
  else noteKey(id, chord, text);
}

// Whether the messages appear (Settings → Shortcuts). The list is kept either way.
let messages = true;
export const keyMessages = {
  subscribe: keyUses.subscribe,
  current: () => messages,
  set(on: boolean) {
    messages = on;
    changed();
  },
};
