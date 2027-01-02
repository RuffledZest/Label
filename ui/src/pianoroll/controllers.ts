// Controller lanes under the piano roll (arranging step 6b): MIDI CCs and pitch bend on
// instrument clips. Engine side: engine/daw/Controllers.h.
//
// A lane is a list of events (beat, value) in MIDI's own units: 0..127 for a CC, -8192..8191
// for pitch bend. A value holds until the lane's next event, as MIDI plays it (steps, not a
// curve). Before a lane's first event the instrument keeps whatever it had (its default).
// Beats are from the clip's content start, as for notes.

import { t } from "../i18n/i18n.ts";

export type ControllerEvent = [beat: number, value: number];
export type ControllerKey = `cc${number}` | "pitchBend";

export type LaneInfo = {
  key: ControllerKey;
  name: string;
  min: number;
  max: number;
  /** Where the lane rests (drawn as a guide): pitch bend's centre, a CC's usual default. */
  rest: number;
  /** On/off controllers (sustain): values snap to min or max. */
  toggle?: boolean;
  format: (value: number) => string;
};

const cc = (n: number, name: string, rest = 0, toggle = false): LaneInfo => ({
  key: `cc${n}`,
  name,
  min: 0,
  max: 127,
  rest,
  toggle,
  format: toggle ? (v) => (v >= 64 ? t("On") : t("Off")) : (v) => `${Math.round(v)}`,
});

/** The lanes offered as tabs, in order. */
export const MAIN_LANES: LaneInfo[] = [
  cc(1, "Mod wheel"),
  cc(11, "Expression", 127),
  cc(64, "Sustain", 0, true),
  {
    key: "pitchBend",
    name: "Pitch bend",
    min: -8192,
    max: 8191,
    rest: 0,
    format: (v) => (Math.round(v) === 0 ? t("Centre") : `${v > 0 ? "+" : ""}${Math.round((v / 8192) * 100)}%`),
  },
];

/** Other CCs with names, offered in the "More" menu. */
export const NAMED: Record<number, string> = {
  2: "Breath",
  4: "Foot pedal",
  5: "Portamento time",
  7: "Volume",
  10: "Pan",
  65: "Portamento",
  66: "Sostenuto",
  67: "Soft pedal",
  71: "Resonance",
  72: "Release",
  73: "Attack",
  74: "Brightness",
};
export const MORE_CCS = Object.keys(NAMED).map(Number);
const TOGGLES = new Set([64, 65, 66, 67]);
const RESTS: Record<number, number> = { 7: 100, 10: 64, 11: 127 };

/** The lane for a key ("cc0".."cc127", "pitchBend"); null for anything else. */
export function laneInfo(key: string): LaneInfo | null {
  const main = MAIN_LANES.find((l) => l.key === key);
  if (main) return main;
  const m = /^cc(\d{1,3})$/.exec(key);
  if (!m || (m[1].length > 1 && m[1].startsWith("0"))) return null;
  const n = Number(m[1]);
  if (n > 127) return null;
  return cc(n, NAMED[n] ? `CC ${n} ${NAMED[n]}` : `CC ${n}`, RESTS[n] ?? 0, TOGGLES.has(n));
}

export const toEvents = (flat: number[] | undefined): ControllerEvent[] => {
  const out: ControllerEvent[] = [];
  if (flat) for (let i = 0; i + 1 < flat.length; i += 2) out.push([flat[i], flat[i + 1]]);
  return out.sort((a, b) => a[0] - b[0]);
};

export const toFlat = (events: ControllerEvent[]): number[] => events.flatMap(([b, v]) => [b, v]);

/** The value in effect at `beat` (the latest event at or before it), or null before the first. */
export function heldAt(events: ControllerEvent[], beat: number): number | null {
  let value: number | null = null;
  for (const [b, v] of events) {
    if (b > beat + EPSILON) break;
    value = v;
  }
  return value;
}

/** A value as the lane keeps it: whole, in range, and on or off for a toggle. */
export function clampValue(lane: LaneInfo, value: number): number {
  const v = Math.max(lane.min, Math.min(lane.max, Math.round(value)));
  return lane.toggle ? (v >= 64 ? lane.max : lane.min) : v;
}

/**
 * Lays a drawn stroke over a lane. The stroke's samples (beat, value; in the order drawn, though
 * only where several share a beat does it matter: the latest counts) are read at each drawing
 * step (see `drawStep`: the grid, or finer on the Pitch bend lane) from the grid line at or before
 * the stroke's first beat up to the grid line after its last, with the stroke's value there
 * (straight lines between samples), and repeats dropped. Events already in that stretch go. The
 * value that was in effect where the stroke ends (or the lane's resting value, on an empty
 * stretch) comes back right after it, so a short swell or bend doesn't leave the controller stuck
 * for the rest of the clip.
 */
export function paint(events: ControllerEvent[], stroke: ControllerEvent[], grid: number, lane: LaneInfo): ControllerEvent[] {
  if (!stroke.length || grid <= 0) return events;
  // Where the stroke passes one beat more than once (a drag straight up or down), the latest
  // value there counts, as the pen would leave it.
  const latest = new Map<number, number>();
  for (const [beat, value] of stroke) latest.set(beat, value);
  const samples = [...latest].sort((a, b) => a[0] - b[0]);
  const from = Math.max(0, Math.floor(samples[0][0] / grid + EPSILON) * grid);
  const lastLine = Math.max(from, Math.floor(samples[samples.length - 1][0] / grid + EPSILON) * grid);
  const to = lastLine + grid; // the stroke covers up to the next grid line

  const before = events.filter(([b]) => b < from - EPSILON);
  const after = events.filter(([b]) => b >= to - EPSILON);
  const resume = heldAt(events, to - EPSILON) ?? lane.rest;

  const painted: ControllerEvent[] = [];
  let last = heldAt(before, from);
  const step = drawStep(lane, grid);
  // Counted in whole steps from `from`, so a long stroke's beats don't drift from adding.
  for (let i = 0, beat = from; beat < to - EPSILON; beat = from + ++i * step) {
    const value = clampValue(lane, sampleAt(samples, beat));
    if (value !== last) painted.push([round(beat), value]);
    last = value;
  }
  // Back to what was there, unless the next event is right at the end anyway.
  const tail: ControllerEvent[] = resume !== last && !(after.length && Math.abs(after[0][0] - to) < EPSILON) ? [[round(to), resume]] : [];
  return [...before, ...painted, ...tail, ...after];
}

/** The finest step (beats) a stroke on the Pitch bend lane is read at: a 32nd of a beat. */
export const BEND_STEP = 1 / 32;

/**
 * How far apart a stroke's events may be (beats). Every lane but Pitch bend puts at most one on
 * each grid line. On the Pitch bend lane a bend read only on the grid is heard as jumps (a
 * two-semitone bend over a beat on the 1/16 grid is four half-semitone steps), so each grid step
 * is split into equal parts of at most `BEND_STEP`; the grid lines stay among them, triplet grids
 * included.
 */
export function drawStep(lane: LaneInfo, grid: number): number {
  if (lane.key !== "pitchBend" || grid <= BEND_STEP + EPSILON) return grid;
  return grid / Math.ceil(grid / BEND_STEP - EPSILON);
}

/** Removes the events between two beats (either order), ends included. */
export function erase(events: ControllerEvent[], from: number, to: number): ControllerEvent[] {
  const [a, b] = from <= to ? [from, to] : [to, from];
  return events.filter(([beat]) => beat < a - EPSILON || beat > b + EPSILON);
}

/** The stroke's value at a beat: straight lines between samples, flat past either end. */
function sampleAt(samples: ControllerEvent[], beat: number): number {
  if (beat <= samples[0][0]) return samples[0][1];
  for (let i = 1; i < samples.length; i++) {
    const [b1, v1] = samples[i];
    if (beat <= b1) {
      const [b0, v0] = samples[i - 1];
      return b1 > b0 ? v0 + ((v1 - v0) * (beat - b0)) / (b1 - b0) : v1;
    }
  }
  return samples[samples.length - 1][1];
}

const EPSILON = 1e-6;
const round = (beat: number) => Math.round(beat * 1e6) / 1e6;
