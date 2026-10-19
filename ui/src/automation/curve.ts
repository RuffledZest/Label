// Automation curves as the engine plays them (Tracktion's AutomationCurve::getValueAt and
// core/utilities/tracktion_Bezier.h), so a lane draws exactly what will be heard.
// Points are flat [seconds, value, curve, ...]; `curve` shapes the segment after its point:
// 0 straight, -0.5..0.5 a single bend, beyond that the bend flattens into a hold at the ends.

import type { AutomationLane } from "../bridge/protocol";

export type Point = { time: number; value: number; curve: number };

export const toPoints = (flat: number[]): Point[] => {
  const points: Point[] = [];
  for (let i = 0; i + 2 < flat.length; i += 3) points.push({ time: flat[i], value: flat[i + 1], curve: flat[i + 2] });
  return points;
};

export const toFlat = (points: Point[]): number[] => points.flatMap((p) => [p.time, p.value, p.curve]);

function bezierPoint(x1: number, y1: number, x2: number, y2: number, c: number): [number, number] {
  const run = x2 - x1;
  const xc = x1 + run / 2;
  const x = xc - (run / 2) * -c;
  if (y2 > y1) {
    const rise = y2 - y1;
    return [x, y1 + rise / 2 + (rise / 2) * -c];
  }
  const rise = y1 - y2;
  return [x, y2 + rise / 2 - (rise / 2) * -c];
}

function bezierEnds(x1: number, y1: number, x2: number, y2: number, c: number) {
  const minic = (Math.abs(c) - 0.5) * 2;
  const run = minic * (x2 - x1);
  const rise = minic * (y2 > y1 ? y2 - y1 : y1 - y2);
  if (c > 0) return { x1: x1 + run, y1, x2, y2: y1 < y2 ? y2 - rise : y2 + rise };
  return { x1, y1: y1 < y2 ? y1 + rise : y1 - rise, x2: x2 - run, y2 };
}

function bezierYFromX(x: number, x1: number, y1: number, xb: number, yb: number, x2: number, y2: number): number {
  if (x1 === x2 || y1 === y2) return y1;
  if (x <= x1) return y1;
  if (x >= x2) return y2;
  const a = x1 - 2 * xb + x2;
  const b = -2 * x1 + 2 * xb;
  const c = x1 - x;
  let t: number;
  if (a === 0) t = -c / b;
  else {
    t = (-b + Math.sqrt(b * b - 4 * a * c)) / (2 * a);
    if (t < 0 || t > 1) t = (-b - Math.sqrt(b * b - 4 * a * c)) / (2 * a);
  }
  return (1 - t) ** 2 * y1 + 2 * t * (1 - t) * yb + t ** 2 * y2;
}

/** The curve's value at `time`; `fallback` when it has no points. */
export function valueAt(points: Point[], time: number, fallback: number): number {
  if (points.length === 0) return fallback;
  // The first point after `time` (Tracktion's nextIndexAfter: strictly later).
  let index = points.findIndex((p) => p.time > time);
  if (index === -1) index = points.length;
  if (index <= 0) return points[0].value;
  if (index >= points.length) return points[points.length - 1].value;

  const p1 = points[index - 1];
  const p2 = points[index];
  if (p1.curve === 0) {
    const alpha = (time - p1.time) / (p2.time - p1.time);
    return p1.value + alpha * (p2.value - p1.value);
  }

  const c = Math.max(-1, Math.min(1, p1.curve * 2));
  const [bx, by] = bezierPoint(p1.time, p1.value, p2.time, p2.value, c);
  if (p1.curve >= -0.5 && p1.curve <= 0.5) return bezierYFromX(time, p1.time, p1.value, bx, by, p2.time, p2.value);

  const ends = bezierEnds(p1.time, p1.value, p2.time, p2.value, p1.curve);
  if (time >= p1.time && time <= ends.x1) return p1.value;
  if (time >= ends.x2 && time <= p2.time) return p2.value;
  return bezierYFromX(time, ends.x1, ends.y1, bx, by, ends.x2, ends.y2);
}

// ---- Values as people read them ----------------------------------------------------------

/** Tracktion's fader law: position 0..1 to dB (the top, 1.0, is +6 dB; 0 is silence). */
export const faderToDb = (pos: number) => (pos > 0 ? 20 * Math.log(pos) + 6 : -Infinity);
export const dbToFader = (db: number) => (db > -100 ? Math.exp((db - 6) / 20) : 0);

export function formatValue(lane: Pick<AutomationLane, "kind" | "min" | "max">, value: number): string {
  if (lane.kind === "volume") {
    const db = faderToDb(value);
    if (db < -60) return "−∞ dB";
    return `${db > 0.05 ? "+" : db < -0.05 ? "−" : ""}${Math.abs(db).toFixed(1)} dB`;
  }
  if (lane.kind === "pan") return Math.abs(value) < 0.005 ? "C" : `${value < 0 ? "L" : "R"}${Math.round(Math.abs(value) * 100)}`;
  const range = lane.max - lane.min;
  const decimals = range >= 100 ? 0 : range >= 10 ? 1 : 2;
  return value.toFixed(decimals);
}

/** Where a value sits in the lane, 0 (bottom) .. 1 (top). */
export const toUnit = (lane: Pick<AutomationLane, "min" | "max">, value: number) =>
  lane.max > lane.min ? (value - lane.min) / (lane.max - lane.min) : 0;
export const fromUnit = (lane: Pick<AutomationLane, "min" | "max">, unit: number) =>
  lane.min + Math.max(0, Math.min(1, unit)) * (lane.max - lane.min);

// ---- Editing --------------------------------------------------------------------------------

/** Adds a point, keeping time order; a point at the same time as another goes after it. Returns the new list and its index. */
export function addPoint(points: Point[], point: Point): { points: Point[]; index: number } {
  let index = points.findIndex((p) => p.time > point.time);
  if (index === -1) index = points.length;
  return { points: [...points.slice(0, index), point, ...points.slice(index)], index };
}

/** Moves a point; it can't pass its neighbours (it stops at their time). */
export function movePoint(points: Point[], index: number, time: number, value: number): Point[] {
  const lo = index > 0 ? points[index - 1].time : 0;
  const hi = index < points.length - 1 ? points[index + 1].time : Infinity;
  const next = points.slice();
  next[index] = { ...points[index], time: Math.max(lo, Math.min(hi, Math.max(0, time))), value };
  return next;
}

export const removePoint = (points: Point[], index: number): Point[] => points.filter((_, i) => i !== index);

/** Bends the segment after point `index`: -1..1 (0 straight). */
export function bendSegment(points: Point[], index: number, curve: number): Point[] {
  if (index < 0 || index >= points.length - 1) return points;
  const next = points.slice();
  next[index] = { ...points[index], curve: Math.max(-1, Math.min(1, curve)) };
  return next;
}

/** The segment (index of its first point) under `time`, or -1 outside the points. */
export function segmentAt(points: Point[], time: number): number {
  for (let i = 0; i < points.length - 1; i++) if (time >= points[i].time && time <= points[i + 1].time) return i;
  return -1;
}

/** Removes the points between two times (a drag across the lane with Shift held, or Delete on a range). */
export const removeBetween = (points: Point[], from: number, to: number): Point[] =>
  points.filter((p) => p.time < Math.min(from, to) || p.time > Math.max(from, to));
