// The comp of a take folder, for drawing a swipe before the engine applies it.
// Mirrors normalise() and swipe() in engine/daw/Takes.cpp (the engine's result is what plays):
// change both together. Tests: tests/ui/comp.test.ts.

import type { CompSegment, TakeState } from "../bridge/protocol";

const EPSILON = 1e-6;

type Span = { start: number; end: number };

/** The comp tidied: inside the folder, gaps silent (-1), a take only where it has audio,
    neighbours with the same take merged. */
export function normalise(folder: Span, takes: Pick<TakeState, "id" | "start" | "end">[], comp: CompSegment[]): CompSegment[] {
  const sorted = [...comp].sort((a, b) => a.start - b.start);
  const pieces: CompSegment[] = [];
  const add = (start: number, end: number, take: number) => {
    if (end - start > EPSILON) pieces.push({ start, end, take });
  };
  let cursor = folder.start;

  for (const segment of sorted) {
    const from = Math.max(segment.start, cursor);
    const to = Math.min(segment.end, folder.end);
    if (to - from <= EPSILON) continue;
    add(cursor, from, -1);
    const take = takes.find((t) => t.id === segment.take);
    if (take) {
      const a = Math.max(from, take.start);
      const b = Math.min(to, take.end);
      if (b - a > EPSILON) {
        add(from, a, -1);
        add(a, b, segment.take);
        add(Math.max(from, b), to, -1);
      } else add(from, to, -1);
    } else add(from, to, -1);
    cursor = to;
  }
  add(cursor, folder.end, -1);

  const merged: CompSegment[] = [];
  for (const p of pieces) {
    const last = merged[merged.length - 1];
    if (last && last.take === p.take && Math.abs(last.end - p.start) < EPSILON) last.end = p.end;
    else merged.push({ ...p });
  }
  return merged;
}

/** The comp with `take` playing from `from` to `to` (only where it has audio). */
export function swipe(
  folder: Span,
  takes: Pick<TakeState, "id" | "start" | "end">[],
  comp: CompSegment[],
  take: number,
  from: number,
  to: number,
): CompSegment[] {
  const t = takes.find((x) => x.id === take);
  if (!t) return comp;
  const a = Math.max(from, folder.start, t.start);
  const b = Math.min(to, folder.end, t.end);
  if (b - a <= EPSILON) return comp;

  const next: CompSegment[] = [];
  for (const s of comp) {
    if (s.start < a) next.push({ start: s.start, end: Math.min(s.end, a), take: s.take });
    if (s.end > b) next.push({ start: Math.max(s.start, b), end: s.end, take: s.take });
  }
  next.push({ start: a, end: b, take });
  return normalise(folder, takes, next);
}

/** The segment playing at `time`, if any. */
export function segmentAt(comp: CompSegment[], time: number): CompSegment | undefined {
  return comp.find((s) => time >= s.start && time < s.end);
}
