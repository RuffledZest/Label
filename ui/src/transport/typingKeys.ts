// Musical typing: the computer's keys as a piano (MusicalTyping.tsx). No React here, so tests/ui
// can run it. Keys are physical positions (KeyboardEvent.code), so the layout is the same on
// QWERTY, QWERTZ and AZERTY keyboards: the home row is the white keys, the row above the black.

/** Semitones above the octave's C for each key. */
export const NOTE_KEYS: Record<string, number> = {
  KeyA: 0, KeyW: 1, KeyS: 2, KeyE: 3, KeyD: 4, KeyF: 5, KeyT: 6, KeyG: 7, KeyY: 8, KeyH: 9, KeyU: 10, KeyJ: 11,
  KeyK: 12, KeyO: 13, KeyL: 14, KeyP: 15, Semicolon: 16, Quote: 17,
};

/** The other keys the mode takes: octave down/up, velocity down/up. */
export const CONTROL_KEYS = ["KeyZ", "KeyX", "KeyC", "KeyV"] as const;

/** Held down, the sustain pedal (MIDI controller 64), as in Logic's musical typing. */
export const SUSTAIN_KEY = "Tab";

export type TypingState = { octave: number; velocity: number };

/** C4 (middle C, MIDI 60) under A, at velocity 100. */
export const DEFAULT_TYPING: TypingState = { octave: 4, velocity: 100 };

/** On a drum kit: its first pad, the kick (C2, MIDI 36), under A, so the keys reach every pad. */
export const KIT_TYPING: TypingState = { octave: 2, velocity: 100 };

/** The key that plays a note, as printed on a QWERTY keyboard ("A"), or null if none does. */
export function keyFor(note: number, state: TypingState): string | null {
  const code = Object.keys(NOTE_KEYS).find((k) => noteFor(k, state) === note);
  if (code === undefined) return null;
  return code === "Semicolon" ? ";" : code === "Quote" ? "'" : code.slice(3);
}

/** How hard a pad is hit by where it's pressed: `up` is 0 at its bottom edge and 1 at its top. */
export function padVelocity(up: number): number {
  return Math.min(1, Math.max(0, up)) * 0.6 + 0.4;
}

/** The MIDI note a key plays, or null for a key that isn't a note (or out of range). */
export function noteFor(code: string, state: TypingState): number | null {
  const step = NOTE_KEYS[code];
  if (step === undefined) return null;
  const note = (state.octave + 1) * 12 + step;
  return note >= 0 && note <= 127 ? note : null;
}

/** What a control key does to the state (octave -1..8, velocity 1..127 in steps of 20 or so). */
export function applyControl(code: string, state: TypingState): TypingState {
  switch (code) {
    case "KeyZ": return { ...state, octave: Math.max(-1, state.octave - 1) };
    case "KeyX": return { ...state, octave: Math.min(8, state.octave + 1) };
    case "KeyC": return { ...state, velocity: Math.max(1, state.velocity - 20) };
    case "KeyV": return { ...state, velocity: Math.min(127, state.velocity + 20) };
    default: return state;
  }
}

/** Does the mode take this key? Plain keys only: Ctrl, Alt and Meta combinations stay shortcuts. */
export function takesKey(e: Pick<KeyboardEvent, "code" | "ctrlKey" | "altKey" | "metaKey">): boolean {
  if (e.ctrlKey || e.altKey || e.metaKey) return false;
  return e.code in NOTE_KEYS || (CONTROL_KEYS as readonly string[]).includes(e.code) || e.code === SUSTAIN_KEY;
}

/** "C4": the note under A, as the status line names the octave. */
export function octaveName(state: TypingState): string {
  return `C${state.octave}`;
}
