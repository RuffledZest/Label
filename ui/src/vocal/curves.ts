// Vocal Editor curves: points (beat, value) joined by straight lines, 0 before the first
// point and after the last (the engine reads them the same way: engine/vocal/core/VocalNotes.h).

export type Point = [beat: number, value: number];

export const toPoints = (flat: number[] | undefined): Point[] => {
  const points: Point[] = [];
  if (flat) for (let i = 0; i + 1 < flat.length; i += 2) points.push([flat[i], flat[i + 1]]);
  return points;
};

export const toFlat = (points: Point[]): number[] => points.flatMap(([b, v]) => [b, v]);

export function valueAt(points: Point[], beat: number): number {
  if (!points.length || beat < points[0][0] || beat > points[points.length - 1][0]) return 0;
  let i = 1;
  while (i < points.length && points[i][0] < beat) i++;
  if (i >= points.length) return points[points.length - 1][1];
  const [b0, v0] = points[i - 1];
  const [b1, v1] = points[i];
  return b1 > b0 ? v0 + ((v1 - v0) * (beat - b0)) / (b1 - b0) : v1;
}

/** A gap small enough to read as "the same place" at any zoom (1/1000 beat). */
const EDGE = 1e-3;

/**
 * Lays a drawn stroke (sorted by beat) over a curve: the stroke replaces the curve between its
 * first and last beat, and the curve either side stays exactly as it was.
 */
export function applyStroke(points: Point[], stroke: Point[]): Point[] {
  if (!stroke.length) return points;
  const a = stroke[0][0];
  const b = stroke[stroke.length - 1][0];
  const before = points.filter(([beat]) => beat < a - EDGE);
  const after = points.filter(([beat]) => beat > b + EDGE);
  const result: Point[] = [...before];
  // Pin the curve's own value at the stroke's edges, so its shape outside doesn't bend to meet it.
  if (before.length) result.push([a - EDGE, valueAt(points, a - EDGE)]);
  result.push(...stroke);
  if (after.length) result.push([b + EDGE, valueAt(points, b + EDGE)]);
  result.push(...after);
  return simplify(result);
}

/** Returns the curve to 0 (automatic) between two beats. */
export function eraseRange(points: Point[], from: number, to: number): Point[] {
  const [a, b] = from <= to ? [from, to] : [to, from];
  return applyStroke(points, [
    [a, 0],
    [b, 0],
  ]);
}

/** Drops points that change nothing: zeros among zeros (0 is the value outside the curve), and
    points on a straight line between their neighbours. */
export function simplify(points: Point[]): Point[] {
  const out: Point[] = [];
  for (let i = 0; i < points.length; i++) {
    const [beat, value] = points[i];
    const prev = out[out.length - 1];
    const next = points[i + 1];
    if (value === 0 && (!prev || prev[1] === 0) && (!next || next[1] === 0)) continue;
    if (prev && next) {
      const t = (beat - prev[0]) / (next[0] - prev[0] || 1);
      const onLine = prev[1] + t * (next[1] - prev[1]);
      if (Math.abs(onLine - value) < 1e-4 * Math.max(1, Math.abs(value))) continue;
    }
    out.push([beat, value]);
  }
  return out;
}

/**
 * A stroke being drawn: one value per pixel column, so moving back over a part redraws it
 * (as a pen would), and a quick move that skips columns fills them in with a straight line.
 */
export class Stroke {
  private columns = new Map<number, number>();
  private last: [x: number, value: number] | null = null;

  add(x: number, value: number) {
    const column = Math.round(x);
    if (this.last) {
      const [x0, v0] = this.last;
      const steps = Math.abs(column - x0);
      for (let s = 1; s < steps; s++) {
        const c = x0 + Math.sign(column - x0) * s;
        this.columns.set(c, v0 + ((value - v0) * s) / steps);
      }
    }
    this.columns.set(column, value);
    this.last = [column, value];
  }

  /** Sorted points, x converted to beats (straight runs reduced to their ends). */
  points(pxPerBeat: number): Point[] {
    const columns = [...this.columns.keys()].sort((a, b) => a - b);
    const points = columns.map((c) => [c / pxPerBeat, this.columns.get(c)!] as Point);
    // Keep the ends even when they are 0: a stroke at 0 still replaces what was under it.
    return points.length > 2 ? [points[0], ...simplify(points.slice(1, -1)), points[points.length - 1]] : points;
  }

  get isEmpty() {
    return this.columns.size === 0;
  }
}
