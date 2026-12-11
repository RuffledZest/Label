// Timeline maths: bars and beats on the song's tempo map (Vocal Pro step 6), one time signature.
//
// A beat is the time signature's denominator note (Tracktion's "length of one beat depends on
// the time signature"), and a tempo is in quarter notes per minute, so one beat lasts
// (60 / bpm) * (4 / denominator) seconds. The song starts at its first tempo; each change is a
// jump to a new tempo at a beat (no ramps), as engine/daw/Tempo.h keeps them.

/** A tempo change as the engine sends it (`ProjectState.tempos`). */
export type TempoChange = { beat: number; bpm: number; time?: number };

/** `bpm` is the song's first tempo; `tempos`, when given, is the whole map (first at beat 0). */
export type Grid = { bpm: number; timeSignature: [number, number]; tempos?: TempoChange[] };

/** A stretch of the song at one tempo: from `beat` (at `time` seconds) to the next one. */
export type TempoSegment = { beat: number; time: number; bpm: number; secondsPerBeat: number };

const secondsPerBeatAt = (bpm: number, denominator: number) => (60 / bpm) * (4 / denominator);

// Grids are rebuilt on every render, but their tempo lists come from the song state and keep
// their identity until it changes: cache by that list.
const cache = new WeakMap<TempoChange[], { denominator: number; segments: TempoSegment[] }>();

/** The song's tempo segments, first at beat 0. Times are worked out here from the beats (the
    engine's `time` is the same sum), so a grid without `tempos` is one segment at `bpm`. */
export function tempoSegments(g: Grid): TempoSegment[] {
  const denominator = g.timeSignature[1];
  const list = g.tempos;
  if (!list || list.length === 0) return [{ beat: 0, time: 0, bpm: g.bpm, secondsPerBeat: secondsPerBeatAt(g.bpm, denominator) }];
  const known = cache.get(list);
  if (known && known.denominator === denominator) return known.segments;

  const valid = list.filter((c) => Number.isFinite(c.beat) && Number.isFinite(c.bpm) && c.bpm > 0 && c.beat >= 0);
  valid.sort((a, b) => a.beat - b.beat);
  const firstBpm = valid[0]?.bpm ?? g.bpm;
  const segments: TempoSegment[] = [{ beat: 0, time: 0, bpm: firstBpm, secondsPerBeat: secondsPerBeatAt(firstBpm, denominator) }];
  for (const c of valid) {
    const last = segments[segments.length - 1];
    if (c.beat <= last.beat) {
      // The first entry (beat 0), or a duplicate: the later one wins, as in the engine.
      last.bpm = c.bpm;
      last.secondsPerBeat = secondsPerBeatAt(c.bpm, denominator);
      continue;
    }
    segments.push({
      beat: c.beat,
      time: last.time + (c.beat - last.beat) * last.secondsPerBeat,
      bpm: c.bpm,
      secondsPerBeat: secondsPerBeatAt(c.bpm, denominator),
    });
  }
  cache.set(list, { denominator, segments });
  return segments;
}

function segmentAtBeat(s: TempoSegment[], beat: number) {
  let i = 0;
  while (i + 1 < s.length && s[i + 1].beat <= beat) i++;
  return s[i];
}

function segmentAtTime(s: TempoSegment[], seconds: number) {
  let i = 0;
  while (i + 1 < s.length && s[i + 1].time <= seconds) i++;
  return s[i];
}

/** Seconds from the song's start at a beat (before beat 0: at the first tempo). */
export function secondsAt(g: Grid, beat: number): number {
  const seg = segmentAtBeat(tempoSegments(g), beat);
  return seg.time + (beat - seg.beat) * seg.secondsPerBeat;
}

/** The beat at a time (before 0 s: at the first tempo). */
export function beatAt(g: Grid, seconds: number): number {
  const seg = segmentAtTime(tempoSegments(g), seconds);
  return seg.beat + (seconds - seg.time) / seg.secondsPerBeat;
}

/** The tempo playing at a time. */
export const bpmAtTime = (g: Grid, seconds: number) => segmentAtTime(tempoSegments(g), seconds).bpm;

/** Seconds per beat at the song's first tempo. */
export const beatSeconds = (g: Grid) => tempoSegments(g)[0].secondsPerBeat;
export const barSeconds = (g: Grid) => beatSeconds(g) * g.timeSignature[0];

/** True when the song has tempo changes after its start. */
export const hasTempoChanges = (g: Grid) => tempoSegments(g).length > 1;

/** The shortest beat anywhere in the song (its fastest tempo), in seconds. */
export const shortestBeatSeconds = (g: Grid) => Math.min(...tempoSegments(g).map((s) => s.secondsPerBeat));

/** "12.3.2": bar.beat.sixteenth, 1-based, like most DAWs. */
export function formatBars(seconds: number, g: Grid): string {
  const totalBeats = Math.max(0, beatAt(g, Math.max(0, seconds))) + 1e-9;
  const bar = Math.floor(totalBeats / g.timeSignature[0]) + 1;
  const beatInBar = Math.floor(totalBeats % g.timeSignature[0]) + 1;
  const sixteenth = Math.floor((totalBeats % 1) * 4) + 1;
  return `${bar}.${beatInBar}.${sixteenth}`;
}

/** "1:05.250" */
export function formatClock(seconds: number): string {
  const s = Math.max(0, seconds);
  const minutes = Math.floor(s / 60);
  const rest = s - minutes * 60;
  return `${minutes}:${rest.toFixed(3).padStart(6, "0")}`;
}

/** A grid step: a whole number of beats (or a quarter or half beat) on the song's tempo map. */
export type Step = { beats: number; grid: Grid };

/**
 * The grid step to snap to at this zoom: the finest of bar / beat / half / quarter beat whose
 * lines are still at least `minPx` apart, at the song's fastest tempo (so the lines never crowd).
 */
export function snapStep(g: Grid, pxPerSecond: number, minPx = 14): Step {
  const beat = shortestBeatSeconds(g);
  const bar = g.timeSignature[0];
  for (const beats of [1 / 4, 1 / 2, 1, bar]) if (beats * beat * pxPerSecond >= minPx) return { beats, grid: g };
  // Very zoomed out: whole multiples of bars.
  let beats = bar;
  while (beats * beat * pxPerSecond < minPx) beats *= 2;
  return { beats, grid: g };
}

/** The time on the grid nearest to `seconds` (never before the start). */
export function snap(seconds: number, step: Step): number {
  const beat = beatAt(step.grid, Math.max(0, seconds));
  return Math.max(0, secondsAt(step.grid, Math.round(beat / step.beats) * step.beats));
}

/** The time a whole number of steps before (negative) or after a time already on the grid. */
export function stepFrom(seconds: number, steps: number, step: Step): number {
  const beat = Math.round(beatAt(step.grid, Math.max(0, seconds)) / step.beats) * step.beats;
  return Math.max(0, secondsAt(step.grid, beat + steps * step.beats));
}

/** A clip's notes: beats from its content start (its start minus the trimmed-off offset), as
    Tracktion places them (TrackItem::getContentStartBeat). `toSeconds` gives seconds from the
    clip's start on the timeline; `toBeat` is its inverse. */
export function clipBeats(g: Grid, clip: { start: number; offset: number }) {
  const contentStart = clip.start - clip.offset;
  const firstBeat = beatAt(g, contentStart);
  return {
    /** The content beat at the clip's own start (what `offset` trims off, in beats). */
    startBeat: beatAt(g, clip.start) - firstBeat,
    toSeconds: (beat: number) => secondsAt(g, firstBeat + beat) - clip.start,
    toBeat: (secondsFromClipStart: number) => beatAt(g, clip.start + secondsFromClipStart) - firstBeat,
  };
}

/** Lines to draw between two times: every beat, and which of them start a bar. */
export function gridLines(g: Grid, from: number, to: number, everyBeats = 1): { time: number; beat: number; bar: boolean }[] {
  const out: { time: number; beat: number; bar: boolean }[] = [];
  const first = Math.max(0, Math.ceil(beatAt(g, Math.max(0, from)) / everyBeats - 1e-9) * everyBeats);
  for (let beat = first; ; beat += everyBeats) {
    const time = secondsAt(g, beat);
    if (time > to || out.length > 20000) break;
    out.push({ time, beat, bar: Math.abs(beat / g.timeSignature[0] - Math.round(beat / g.timeSignature[0])) < 1e-9 });
  }
  return out;
}

/**
 * The bar and beat lines behind the lanes, as CSS mask layers (one pair per tempo segment, each
 * a repeating gradient clipped to its stretch of the song, phased so lines fall on the beats).
 * Bar lines are opaque in the mask, beat lines 40%: the lane's line colour sets the rest.
 */
export function gridMask(g: Grid, pxPerSecond: number, width: number): { image: string; size: string; position: string } {
  const segments = tempoSegments(g);
  const perBar = g.timeSignature[0];
  const images: string[] = [];
  const sizes: string[] = [];
  const positions: string[] = [];
  const px = (n: number) => `${Math.round(n * 1000) / 1000}px`;
  segments.forEach((s, i) => {
    const x0 = s.time * pxPerSecond;
    const x1 = i + 1 < segments.length ? segments[i + 1].time * pxPerSecond : width;
    if (x1 <= x0) return;
    const beatPx = s.secondsPerBeat * pxPerSecond;
    for (const [period, phase, alpha] of [
      [beatPx * perBar, (Math.ceil(s.beat / perBar - 1e-9) * perBar - s.beat) * beatPx, 1],
      [beatPx, (Math.ceil(s.beat - 1e-9) - s.beat) * beatPx, 0.4],
    ] as const) {
      const line = `rgb(0 0 0 / ${alpha})`;
      // Stops from (phase - period) to phase: one period, so the lines repeat at phase + k * period.
      images.push(`repeating-linear-gradient(to right, ${line} ${px(phase - period)}, ${line} ${px(phase - period + 1)}, transparent ${px(phase - period + 1)}, transparent ${px(phase)})`);
      sizes.push(`${px(x1 - x0)} 100%`);
      positions.push(`${px(x0)} 0`);
    }
  });
  return { image: images.join(", "), size: sizes.join(", "), position: positions.join(", ") };
}
