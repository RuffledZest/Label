// The step grid for a drum track's clips: each row is a drum, each cell a step that is hit or not.
// The steps are the clip's ordinary notes, so both tools edit the same clip. Pure functions:
// tests/ui/steps.test.ts. Times are in beats from the clip's content start, as in Note.
import type { Note } from "../bridge/protocol.ts";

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

/** The step a hit belongs to: the nearest, as a played hit may be a little early or late. */
export const cellOf = (start: number, step: number) => Math.round(start / step);

/** The step at a place in the grid. */
export const cellAt = (beat: number, step: number) => Math.max(0, Math.floor(beat / step + 1e-6));

/** The hit in a drum's step, as an index into `notes`; -1 for an empty step. */
export const hitIn = (notes: readonly Note[], pitch: number, cell: number, step: number) =>
  notes.findIndex((n) => n.pitch === pitch && cellOf(n.start, step) === cell);

/** A drum's steps from one to another (either way round) filled. Steps already hit stay as they are. */
export function fillSteps(notes: readonly Note[], pitch: number, a: number, b: number, step: number, velocity = 100): Note[] {
  const out = [...notes];
  for (let cell = Math.min(a, b); cell <= Math.max(a, b); cell++)
    if (hitIn(notes, pitch, cell, step) < 0) out.push({ pitch, start: cell * step, length: step, velocity });
  return out;
}

/** A drum's steps from one to another (either way round) emptied. */
export const clearSteps = (notes: readonly Note[], pitch: number, a: number, b: number, step: number): Note[] =>
  notes.filter((n) => {
    const cell = cellOf(n.start, step);
    return n.pitch !== pitch || cell < Math.min(a, b) || cell > Math.max(a, b);
  });

/** These hits louder or quieter by the same amount. */
export const changeLoudness = (notes: readonly Note[], indices: readonly number[], by: number): Note[] =>
  notes.map((n, i) => (indices.includes(i) ? { ...n, velocity: Math.max(1, Math.min(127, Math.round(n.velocity + by))) } : n));
