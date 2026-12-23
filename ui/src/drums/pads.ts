/** The drum pads' order on screen and how their settings read. No React here: tests/ui/pads.test.ts. */

const COLUMNS = 4;

/** Pads as drum machines lay them out: four a row, the lowest note at the bottom left. */
export function padRows<T>(pads: readonly T[]): T[] {
  const rows: T[][] = [];
  for (let i = 0; i < pads.length; i += COLUMNS) rows.unshift(pads.slice(i, i + COLUMNS));
  return rows.flat();
}

/** The pad an arrow key goes to, by index in note order (0 at the bottom left); the same at an edge. */
export function nextPad(at: number, key: string, count: number): number {
  const column = at % COLUMNS;
  if (key === "ArrowRight" && column < COLUMNS - 1 && at + 1 < count) return at + 1;
  if (key === "ArrowLeft" && column > 0) return at - 1;
  if (key === "ArrowUp" && at + COLUMNS < count) return at + COLUMNS;
  if (key === "ArrowDown" && at >= COLUMNS) return at - COLUMNS;
  return at;
}

/** What of a pad's file its waveform shows, in seconds: the part it plays with half as much again on
    either side, so a slice of a long loop can be seen and its ends moved out. */
export function viewOf({ start, end, length }: { start: number; end: number; length: number }): [number, number] {
  const to = end > 0 ? Math.min(end, length) : length;
  const margin = Math.max(0.02, (to - start) / 2);
  return [Math.max(0, start - margin), Math.min(length, to + margin)];
}

const SHORTEST = 0.03;
const LONGEST = 10;

/** The Decay slider: 0 is the shortest, 1 (the right end) the sound as recorded, which is kept as 0 s. */
export const decayAt = (position: number) => (position >= 1 ? 0 : SHORTEST * (LONGEST / SHORTEST) ** Math.max(0, position));
export const decayPosition = (seconds: number) =>
  seconds <= 0 ? 1 : Math.min(0.999, Math.max(0, Math.log(seconds / SHORTEST) / Math.log(LONGEST / SHORTEST)));

export const seconds = (s: number) => (s < 1 ? `${Math.round(s * 1000)} ms` : `${s.toFixed(1)} s`);
export const decibels = (db: number) => `${db > 0 ? "+" : ""}${db.toFixed(1)} dB`;
export const semitones = (st: number) => `${st > 0 ? "+" : ""}${Number.isInteger(st) ? st : st.toFixed(1)} st`;
export const panning = (pan: number) => {
  const percent = Math.round(Math.abs(pan) * 100);
  return percent === 0 ? "C" : `${pan < 0 ? "L" : "R"}${percent}`;
};
