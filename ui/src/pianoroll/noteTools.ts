import type { Note } from "../bridge/protocol.ts";
import { inScale, type Scale } from "../pitch/pitch.ts";
import { MIN_NOTE, type Edited } from "./noteEdits.ts";

/** What the piano roll's note menu does to the selected notes, and whole chords from one note.
    Pure functions, as noteEdits.ts. No React here: tests/ui/noteTools.test.ts. */

const EPSILON = 1e-6;
/** Notes that start this close together (beats) are one chord. */
const TOGETHER = 1 / 32;

const chosen = (notes: readonly Note[], selected: Iterable<number>) => [...new Set(selected)].filter((i) => notes[i]);
const replaced = (notes: readonly Note[], changes: Map<number, Note>) => notes.map((n, i) => changes.get(i) ?? n);

// ---- Chords -------------------------------------------------------------------------------------

/** steps: semitones above the root. inKey: which of the song's key's notes, counted from the root. */
export type Chord = { id: string } & ({ steps: number[] } | { inKey: number[] });

export const CHORDS: readonly Chord[] = [
  { id: "key", inKey: [2, 4] },
  { id: "key7", inKey: [2, 4, 6] },
  { id: "major", steps: [4, 7] },
  { id: "minor", steps: [3, 7] },
  { id: "major7", steps: [4, 7, 11] },
  { id: "minor7", steps: [3, 7, 10] },
  { id: "dominant7", steps: [4, 7, 10] },
  { id: "sus2", steps: [2, 7] },
  { id: "sus4", steps: [5, 7] },
  { id: "diminished", steps: [3, 6] },
  { id: "augmented", steps: [4, 8] },
  { id: "fifth", steps: [7] },
  { id: "octave", steps: [12] },
];

/** The chord's notes from its root up, those past the top of the keyboard left out. A chord in the key
    on a note outside it starts from the key's note below, as the Chords effect plays it. */
export function chordPitches(chord: Chord, root: number, scale: Scale): number[] {
  if ("steps" in chord) return [root, ...chord.steps.map((s) => root + s)].filter((p) => p <= 127);
  while (root > 0 && !inScale(scale, root)) root--;
  const above: number[] = [];
  for (let p = root + 1; p <= 127 && above.length < Math.max(...chord.inKey); p++) if (inScale(scale, p)) above.push(p);
  return [root, ...chord.inKey.flatMap((nth) => above[nth - 1] ?? [])];
}

/** Each selected note becomes the root of a chord as long and as loud as it. A chord note that is
    there already isn't doubled, nor is a root that moves onto one. The chords are selected. Nothing when nothing was added. */
export function makeChords(notes: Note[], selected: Iterable<number>, chord: Chord, scale: Scale): Edited | null {
  const roots = chosen(notes, selected);
  const out = [...notes], select = new Set(roots), merged = new Set<number>();
  for (const i of roots) {
    const [pitch, ...above] = chordPitches(chord, notes[i].pitch, scale);
    const root = { ...notes[i], pitch };
    const at = (pitch: number) => out.findIndex((n, j) => j !== i && !merged.has(j) && n.pitch === pitch && Math.abs(n.start - root.start) < TOGETHER);
    const same = pitch === notes[i].pitch ? -1 : at(pitch);
    if (same >= 0) {
      merged.add(i);
      select.delete(i);
      select.add(same);
    } else out[i] = root;
    for (const pitch of above) {
      const there = at(pitch);
      select.add(there >= 0 ? there : out.push({ pitch, start: root.start, length: root.length, velocity: root.velocity }) - 1);
    }
  }
  if (!out.some((n, i) => n.pitch !== notes[i]?.pitch) && !merged.size) return null;
  const left = out.map((_, i) => i).filter((i) => !merged.has(i));
  return { notes: left.map((i) => out[i]), select: [...select].map((i) => left.indexOf(i)) };
}

// ---- Time ---------------------------------------------------------------------------------------

/** Each selected note lasts until the next selected one starts (a chord's notes together). The last
    ones keep their length. Nothing when none changes. */
export function legato(notes: Note[], selected: Iterable<number>): Edited | null {
  const picked = chosen(notes, selected);
  const starts = picked.map((i) => notes[i].start).sort((a, b) => a - b);
  const changes = new Map<number, Note>();
  for (const i of picked) {
    const next = starts.find((s) => s > notes[i].start + TOGETHER);
    if (next !== undefined && Math.abs(next - notes[i].start - notes[i].length) > EPSILON) changes.set(i, { ...notes[i], length: next - notes[i].start });
  }
  return changes.size ? { notes: replaced(notes, changes), select: picked } : null;
}

/** The selected notes of each chord start one after another, from the lowest up, `by` beats apart.
    They end where they did. Nothing without a chord. */
export function strum(notes: Note[], selected: Iterable<number>, by = 1 / 24): Edited | null {
  const picked = chosen(notes, selected).sort((a, b) => notes[a].start - notes[b].start);
  const changes = new Map<number, Note>();
  for (let from = 0; from < picked.length; ) {
    let to = from + 1;
    while (to < picked.length && notes[picked[to]].start - notes[picked[from]].start < TOGETHER) to++;
    const chord = picked.slice(from, to).sort((a, b) => notes[a].pitch - notes[b].pitch);
    chord.forEach((i, nth) => {
      const n = notes[i], start = notes[picked[from]].start + nth * by, end = n.start + n.length;
      if (chord.length > 1) changes.set(i, { ...n, start, length: Math.max(MIN_NOTE, end - start) });
    });
    from = to;
  }
  return changes.size ? { notes: replaced(notes, changes), select: picked } : null;
}

/** The selected notes backwards in time, in the same place. */
export function reverse(notes: Note[], selected: Iterable<number>): Edited | null {
  const picked = chosen(notes, selected);
  if (picked.length < 2) return null;
  const first = Math.min(...picked.map((i) => notes[i].start));
  const end = Math.max(...picked.map((i) => notes[i].start + notes[i].length));
  return { notes: replaced(notes, new Map(picked.map((i) => [i, { ...notes[i], start: Math.max(0, first + end - notes[i].start - notes[i].length) }]))), select: picked };
}

/** Cuts the selected notes into pieces a grid step long, counted from each note's start. The pieces
    are selected. Nothing when none is longer than a step. */
export function chop(notes: Note[], selected: Iterable<number>, grid: number): Edited | null {
  const targets = new Set(chosen(notes, selected));
  if (grid < MIN_NOTE || ![...targets].some((i) => notes[i].length > grid + EPSILON)) return null;
  const out: Note[] = [], select: number[] = [];
  notes.forEach((n, i) => {
    if (!targets.has(i)) return void out.push(n);
    const pieces = Math.max(1, Math.ceil(n.length / grid - EPSILON));
    for (let k = 0; k < pieces; k++) {
      const length = Math.min(grid, n.length - k * grid);
      if (k && length < MIN_NOTE - EPSILON) out[out.length - 1] = { ...out[out.length - 1], length: grid + length }; // no sliver at the end
      else select.push(out.push({ ...n, start: n.start + k * grid, length: pieces > 1 ? length : n.length }) - 1);
    }
  });
  return { notes: out, select };
}

// ---- Feel ---------------------------------------------------------------------------------------

/** Small differences in time (up to 1/40 beat either way) and loudness (up to 10), as played by hand.
    Notes of the same pitch keep their order, and a moved note doesn't run into the next one: a selected
    note before it is shortened (never below MIN_NOTE), and a move is held back where that can't be done.
    Notes that aren't selected don't change; overlaps that were there before aren't made longer. */
export function humanize(notes: Note[], selected: Iterable<number>, random: () => number = Math.random): Edited | null {
  const picked = chosen(notes, selected);
  if (!picked.length) return null;
  const moves = new Set(picked);
  const either = () => random() * 2 - 1;
  const endOf = (n: Note) => n.start + n.length;
  // The nearest note of the same pitch on each side, by where the notes start now.
  const rows = new Map<number, number[]>();
  notes.forEach((n, j) => {
    const row = rows.get(n.pitch);
    if (row) row.push(j);
    else rows.set(n.pitch, [j]);
  });
  const before = new Map<number, number>(), after = new Map<number, number>();
  for (const row of rows.values()) {
    row.sort((a, b) => notes[a].start - notes[b].start || a - b);
    for (let k = 1; k < row.length; k++) {
      before.set(row[k], row[k - 1]);
      after.set(row[k - 1], row[k]);
    }
  }
  // Two moving neighbours each go at most half the way, leaving MIN_NOTE between their starts.
  const halfWay = (a: Note, b: Note) => Math.max(0, (b.start - a.start - MIN_NOTE) / 2);
  const changes = new Map<number, Note>();
  for (const i of picked) {
    const n = notes[i], b = before.get(i), a = after.get(i);
    let earliest = 0, latest = Infinity;
    if (b !== undefined) {
      if (endOf(notes[b]) > n.start + EPSILON) earliest = n.start; // they overlap already: not further
      else earliest = moves.has(b) ? n.start - halfWay(notes[b], n) : endOf(notes[b]);
    }
    if (a !== undefined) {
      if (endOf(n) > notes[a].start + EPSILON) latest = n.start;
      else latest = moves.has(a) ? n.start + halfWay(n, notes[a]) : Math.max(n.start, notes[a].start - MIN_NOTE);
    }
    const start = Math.min(latest, Math.max(earliest, 0, n.start + either() / 40));
    changes.set(i, { ...n, start, velocity: Math.max(1, Math.min(127, Math.round(n.velocity + either() * 10))) });
  }
  // A moved note that now runs into the next note of its pitch ends where that one starts.
  for (const i of picked) {
    const a = after.get(i);
    if (a === undefined || endOf(notes[i]) > notes[a].start + EPSILON) continue;
    const moved = changes.get(i)!, next = (changes.get(a) ?? notes[a]).start;
    if (endOf(moved) > next) changes.set(i, { ...moved, length: next - moved.start });
  }
  return { notes: replaced(notes, changes), select: picked };
}
