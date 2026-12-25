// Note editing in the piano roll (arranging step 6a): copy and paste, duplicate, split, join,
// and quantize with strength and swing. Pure functions over a clip's notes, so each is one
// clip.setNotes (one undo step) and can be tested without the editor.
// Times are in beats from the clip's content start, as in Note.
import type { Note } from "../bridge/protocol.ts";

const EPSILON = 1e-6;
/** The shortest note these edits make (as the editor's MIN_LENGTH). */
export const MIN_NOTE = 1 / 16;

/** The result of an edit: the clip's notes, and which of them to select afterwards. */
export type Edited = { notes: Note[]; select: number[] };

// ---- Copy, paste, duplicate ---------------------------------------------------------------------

/** Notes on the clipboard: their times are from the first copied note's start. */
export type NoteClip = { notes: Note[]; length: number };

/** The selected notes for the clipboard (nothing for no selection). */
export function copyNotes(notes: Note[], selected: Iterable<number>): NoteClip | null {
  const picked = [...selected].filter((i) => notes[i]).map((i) => notes[i]);
  if (!picked.length) return null;
  const first = Math.min(...picked.map((n) => n.start));
  const end = Math.max(...picked.map((n) => n.start + n.length));
  return { notes: picked.map((n) => ({ ...n, start: n.start - first })).sort(byTime), length: end - first };
}

/** The clipboard's notes added at `at` (beats); the pasted notes are selected. Into a vocal clip,
    a note without a lyric gets "a" (as a drawn note does); into an instrument clip, notes lose
    what only singing uses (lyric, sounds, vibrato, glide). */
export function pasteNotes(notes: Note[], clip: NoteClip, at: number, vocal = false): Edited {
  const start = Math.max(0, at);
  const pasted = clip.notes.map((n): Note => {
    const placed = { ...n, start: n.start + start };
    if (vocal) return placed.lyric ? placed : { ...placed, lyric: "a" };
    return { pitch: placed.pitch, start: placed.start, length: placed.length, velocity: placed.velocity };
  });
  return { notes: [...notes, ...pasted], select: pasted.map((_, i) => notes.length + i) };
}

/** Where a paste goes: at the playhead while it's inside the clip, else right after the copied
    notes' original place (`after`, beats) when known, else at the clip's start. */
export function pastePosition(playhead: number | null, region: { start: number; end: number }, after: number | null): number {
  if (playhead !== null && playhead >= region.start - EPSILON && playhead < region.end - EPSILON) return playhead;
  return after ?? region.start;
}

/** A copy of the selected notes right after them (the copy starts where the selection ends, on
    the grid step after it when the selection doesn't end on one); the copies are selected. */
export function duplicateNotes(notes: Note[], selected: Iterable<number>, grid: number, vocal = false): Edited | null {
  const picked = [...selected].filter((i) => notes[i]);
  const clip = copyNotes(notes, picked);
  if (!clip) return null;
  const first = Math.min(...picked.map((i) => notes[i].start));
  const span = grid > 0 ? Math.max(grid, Math.ceil(clip.length / grid - EPSILON) * grid) : clip.length;
  return pasteNotes(notes, clip, first + span, vocal);
}

// ---- Split and join -----------------------------------------------------------------------------

/** Splits each selected note that `at` (beats) falls inside, more than MIN_NOTE from both ends.
    The second part keeps the pitch and velocity; on a vocal track it holds the sound ("+"), and
    the sounds, vibrato and glide stay with the first part. Both parts are selected. */
export function splitNotes(notes: Note[], selected: Iterable<number>, at: number, vocal: boolean): Edited | null {
  const targets = new Set(selected);
  const out: Note[] = [];
  const select: number[] = [];
  let split = 0;

  notes.forEach((n, i) => {
    const inside = targets.has(i) && at > n.start + MIN_NOTE - EPSILON && at < n.start + n.length - MIN_NOTE + EPSILON;
    if (!inside) {
      out.push(n);
      if (targets.has(i)) select.push(out.length - 1);
      return;
    }
    split++;
    const first = { ...n, length: at - n.start };
    const second: Note = { pitch: n.pitch, start: at, length: n.start + n.length - at, velocity: n.velocity };
    if (vocal) second.lyric = "+";
    out.push(first, second);
    select.push(out.length - 2, out.length - 1);
  });

  return split ? { notes: out, select } : null;
}

/** Joins the selected notes of each pitch into one, from the first one's start to the last one's
    end (Logic's and FL's "join"/"glue": gaps between them are filled). The first note keeps its
    velocity, lyric and how it's sung. Pitches with one selected note are left alone; the joined
    notes are selected. Nothing when no pitch has two. */
export function joinNotes(notes: Note[], selected: Iterable<number>): Edited | null {
  const chosen = new Set(selected);
  const byPitch = new Map<number, number[]>();
  for (const i of chosen) {
    if (!notes[i]) continue;
    byPitch.set(notes[i].pitch, [...(byPitch.get(notes[i].pitch) ?? []), i]);
  }

  const joined = new Map<number, Note>(); // first note's index -> the joined note
  const gone = new Set<number>();
  for (const indices of byPitch.values()) {
    if (indices.length < 2) continue;
    indices.sort((a, b) => notes[a].start - notes[b].start);
    const first = notes[indices[0]];
    const end = Math.max(...indices.map((i) => notes[i].start + notes[i].length));
    joined.set(indices[0], { ...first, length: end - first.start });
    indices.slice(1).forEach((i) => gone.add(i));
  }
  if (!joined.size) return null;

  const out: Note[] = [];
  const select: number[] = [];
  notes.forEach((n, i) => {
    if (gone.has(i)) return;
    out.push(joined.get(i) ?? n);
    if (joined.has(i) || chosen.has(i)) select.push(out.length - 1);
  });
  return { notes: out, select };
}

// ---- Quantize -----------------------------------------------------------------------------------

export type Quantize = {
  /** The grid step, in beats. */
  grid: number;
  /** 0..1: how far notes move toward the grid (1 = onto it). */
  strength: number;
  /** 0..1: how late every second grid line is played. 0 is straight; 1 moves it a third of a step
      later, so a pair of steps plays long-short as triplets (2:1). Same as the AI's quantize. */
  swing: number;
  /** Where the bar that `beat` is in starts, in the notes' beats: swing counts steps from there, so
      a bar's first note is never late, whatever the time signature and wherever the clip starts.
      Default: one bar, from beat 0. */
  barStart?: (beat: number) => number;
};

/** The grid line nearest `beat`, with swing: every second line of its bar is later. */
export function swungGridLine(beat: number, grid: number, swing: number, barStart: (beat: number) => number = () => 0): number {
  if (grid <= 0) return beat;
  const line = Math.round(beat / grid);
  const inBar = line - Math.round(barStart(line * grid) / grid);
  const late = Math.abs(inBar % 2) === 1 ? (grid * clamp01(swing)) / 3 : 0;
  return line * grid + late;
}

/** Moves the starts and ends of the notes at `indices` toward the (swung) grid. At full strength
    without swing a note lands on the grid and is at least one step long, as the Q key always did.
    Returns the notes, and how many moved. */
export function quantizeNotes(notes: Note[], indices: Iterable<number>, q: Quantize): { notes: Note[]; changed: number } {
  const targets = new Set(indices);
  const strength = clamp01(q.strength);
  let changed = 0;

  const next = notes.map((n, i) => {
    if (!targets.has(i) || q.grid <= 0) return n;
    const startLine = Math.max(0, swungGridLine(n.start, q.grid, q.swing, q.barStart));
    const endLine = Math.max(startLine + minimumAfter(startLine, q), swungGridLine(n.start + n.length, q.grid, q.swing, q.barStart));
    const start = Math.max(0, n.start + (startLine - n.start) * strength);
    const end = n.start + n.length + (endLine - (n.start + n.length)) * strength;
    const length = Math.max(MIN_NOTE, end - start);
    if (Math.abs(start - n.start) > EPSILON || Math.abs(length - n.length) > EPSILON) changed++;
    return { ...n, start, length };
  });

  return { notes: next, changed };
}

/** The next swung grid line after `line`, as a distance (a note on the grid is at least that long). */
function minimumAfter(line: number, q: Quantize) {
  return swungGridLine(line + q.grid, q.grid, q.swing, q.barStart) - line;
}

function clamp01(x: number) {
  return Math.max(0, Math.min(1, Number.isFinite(x) ? x : 0));
}

function byTime(a: Note, b: Note) {
  return a.start - b.start || a.pitch - b.pitch;
}
