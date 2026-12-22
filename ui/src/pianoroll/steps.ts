// The step grid for a drum track's clips: each row is a drum, each cell a step that is hit or not.
// The steps are the clip's ordinary notes, so both tools edit the same clip. Pure functions:
// tests/ui/steps.test.ts. Times are in beats from the clip's content start, as in Note.
import type { Note } from "../bridge/protocol.ts";
import type { Edited } from "./noteEdits.ts";

/** A step size: a fraction of a whole note, or two thirds of one (three in the time of two). */
export type StepSize = { name: string; triplet?: boolean; whole: number };

export const STEP_SIZES: readonly StepSize[] = [
  { name: "1/4", whole: 1 / 4 },
  { name: "1/8", whole: 1 / 8 },
  { name: "1/8", triplet: true, whole: 1 / 12 },
  { name: "1/16", whole: 1 / 16 },
  { name: "1/16", triplet: true, whole: 1 / 24 },
  { name: "1/32", whole: 1 / 32 },
];

/** A step in beats, where a beat is the time signature's bottom number (`denominator`). */
export const stepBeats = (size: StepSize, denominator: number) => size.whole * denominator;

/** The grid a clip's steps are on. Steps are counted from the song's start, so they fall on its
    beats wherever the clip starts: `origin` is the song beat at the clip's beat 0. */
export type StepGrid = { step: number; origin: number };

const EPSILON = 1e-6;

/** The step a hit belongs to: the nearest, as a played hit may be a little early or late. */
export const cellOf = (start: number, g: StepGrid) => Math.round((start + g.origin) / g.step);

/** The step at a place in the grid. */
export const cellAt = (beat: number, g: StepGrid) => Math.floor((beat + g.origin) / g.step + EPSILON);

/** Where a step starts, in the clip's beats. Negative: before the clip's content, where no hit can go. */
export const cellStart = (cell: number, g: StepGrid) => {
  const start = cell * g.step - g.origin;
  return Math.abs(start) < EPSILON ? 0 : start;
};

/** The hits in a drum's step, as indices into `notes` (more than one when some are on a finer grid). */
export const hitsIn = (notes: readonly Note[], pitch: number, cell: number, g: StepGrid): number[] =>
  notes.flatMap((n, i) => (n.pitch === pitch && cellOf(n.start, g) === cell ? [i] : []));

/** A drum's steps from one to another (either way round) filled. Steps already hit stay as they are. */
export function fillSteps(notes: readonly Note[], pitch: number, a: number, b: number, g: StepGrid, velocity = 100): Note[] {
  const out = [...notes];
  for (let cell = Math.min(a, b); cell <= Math.max(a, b); cell++) {
    const start = cellStart(cell, g);
    if (start >= 0 && !hitsIn(notes, pitch, cell, g).length) out.push({ pitch, start, length: g.step, velocity });
  }
  return out;
}

/** A drum's steps from one to another (either way round) emptied. */
export const clearSteps = (notes: readonly Note[], pitch: number, a: number, b: number, g: StepGrid): Note[] =>
  notes.filter((n) => {
    const cell = cellOf(n.start, g);
    return n.pitch !== pitch || cell < Math.min(a, b) || cell > Math.max(a, b);
  });

/** The selected hits again right after themselves: in the next beat when they fit in one, else in
    the next bar (or bars), so a repeated bar keeps its place in the bar. A step that is hit
    already keeps its hit. */
export function repeatSteps(notes: readonly Note[], selected: Iterable<number>, g: StepGrid, beatsPerBar: number): Edited | null {
  const picked = [...selected].filter((i) => notes[i]);
  if (!picked.length) return null;
  const cells = picked.map((i) => cellOf(notes[i].start, g));
  const length = (Math.max(...cells) - Math.min(...cells) + 1) * g.step;
  const unit = length <= 1 + EPSILON ? 1 : beatsPerBar;
  const by = Math.ceil(length / unit - EPSILON) * unit;
  const out = [...notes], select: number[] = [];
  for (const i of picked) {
    const copy = { ...notes[i], start: notes[i].start + by };
    const there = hitsIn(notes, copy.pitch, cellOf(copy.start, g), g);
    if (there.length) select.push(...there);
    else select.push(out.push(copy) - 1);
  }
  return { notes: out, select: [...new Set(select)] };
}

/** These hits louder or quieter by the same amount. */
export const changeLoudness = (notes: readonly Note[], indices: readonly number[], by: number): Note[] =>
  notes.map((n, i) => (indices.includes(i) ? { ...n, velocity: Math.max(1, Math.min(127, Math.round(n.velocity + by))) } : n));
