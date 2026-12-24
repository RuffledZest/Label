// Timeline maths: bars and beats on the song's tempo map (Vocal Pro step 6) and time-signature
// changes (arranging step 2: a change sets how many beats its bars have; the beat itself, the
// bottom number, is the song's own throughout, so meters move bar lines, never times).
//
// A beat is the time signature's denominator note (Tracktion's "length of one beat depends on
// the time signature"), and a tempo is in quarter notes per minute, so one beat lasts
// (60 / bpm) * (4 / denominator) seconds. The song starts at its first tempo; each change is a
// jump to a new tempo at a beat, or glides from there to the next one's. The engine plays a glide as
// short steps of one tempo each and sends them, so a glide is just more segments here
// (engine/daw/Tempo.h).

/** A tempo change as the engine sends it (`ProjectState.tempos`). */
export type TempoChange = { beat: number; bpm: number; time?: number; ramp?: boolean; steps?: { beat: number; bpm: number }[] };

/** A time-signature change as the engine sends it (`ProjectState.timeSignatures`). */
export type MeterChange = { beat: number; numerator: number; bar?: number };

/** `bpm` is the song's first tempo; `tempos`, when given, is the whole map (first at beat 0).
    `timeSignature` is the song's own; `meters`, when given, its changes (first at beat 0). */
export type Grid = { bpm: number; timeSignature: [number, number]; tempos?: TempoChange[]; meters?: MeterChange[] };

/** A stretch of bars with one numerator: from `beat`, which is bar `bar` (1-based). */
export type MeterSegment = { beat: number; bar: number; numerator: number };

const meterCache = new WeakMap<MeterChange[], { first: number; segments: MeterSegment[] }>();

/** The song's meters with their bar numbers, first at beat 0 (bar 1). Changes off a bar line of
    the one before are dropped, as the engine does. */
export function meterSegments(g: Grid): MeterSegment[] {
  const first = Math.max(1, g.timeSignature[0] || 4);
  const list = g.meters;
  if (!list || list.length <= 1) return [{ beat: 0, bar: 1, numerator: list?.[0]?.numerator ?? first }];
  const known = meterCache.get(list);
  if (known && known.first === first) return known.segments;
  const sorted = list.filter((m) => Number.isFinite(m.beat) && m.beat >= 0 && m.numerator >= 1).sort((a, b) => a.beat - b.beat);
  const segments: MeterSegment[] = [{ beat: 0, bar: 1, numerator: sorted[0]?.beat === 0 ? sorted[0].numerator : first }];
  for (const m of sorted) {
    if (m.beat <= 0) continue;
    const last = segments[segments.length - 1];
    const bars = (m.beat - last.beat) / last.numerator;
    if (bars < 1 - 1e-9 || Math.abs(bars - Math.round(bars)) > 1e-6) continue;
    segments.push({ beat: m.beat, bar: last.bar + Math.round(bars), numerator: m.numerator });
  }
  meterCache.set(list, { first, segments });
  return segments;
}

function meterAtBeat(s: MeterSegment[], beat: number) {
  let i = 0;
  while (i + 1 < s.length && s[i + 1].beat <= beat + 1e-9) i++;
  return s[i];
}

/** Where a beat is in bars: `bar` (1-based), `beatInBar` (0-based, fractional) and that bar's
    numerator. Before beat 0: bar 1. */
export function barAt(g: Grid, beat: number): { bar: number; beatInBar: number; numerator: number } {
  const b = Math.max(0, beat);
  const m = meterAtBeat(meterSegments(g), b);
  const into = b - m.beat + 1e-9;
  const whole = Math.floor(into / m.numerator);
  return { bar: m.bar + whole, beatInBar: Math.max(0, b - m.beat - whole * m.numerator), numerator: m.numerator };
}

/** The beat where bar `bar` (1-based) starts. */
export function beatOfBar(g: Grid, bar: number): number {
  const s = meterSegments(g);
  let i = 0;
  while (i + 1 < s.length && s[i + 1].bar <= bar) i++;
  return s[i].beat + (bar - s[i].bar) * s[i].numerator;
}

/** True when the song's time signature changes along it. */
export const hasMeterChanges = (g: Grid) => meterSegments(g).length > 1;

/** A stretch of the song at one tempo: from `beat` (at `time` seconds) to the next one. `change`
    is the tempo change it belongs to (its index in `Grid.tempos`; a glide has many segments). */
export type TempoSegment = { beat: number; time: number; bpm: number; secondsPerBeat: number; change: number };

const secondsPerBeatAt = (bpm: number, denominator: number) => (60 / bpm) * (4 / denominator);

// Grids are rebuilt on every render, but their tempo lists come from the song state and keep
// their identity until it changes: cache by that list.
const cache = new WeakMap<TempoChange[], { denominator: number; segments: TempoSegment[] }>();

/** The song's tempo segments, first at beat 0. Times are worked out here from the beats (the
    engine's `time` is the same sum), so a grid without `tempos` is one segment at `bpm`. */
export function tempoSegments(g: Grid): TempoSegment[] {
  const denominator = g.timeSignature[1];
  const list = g.tempos;
  if (!list || list.length === 0) return [{ beat: 0, time: 0, bpm: g.bpm, secondsPerBeat: secondsPerBeatAt(g.bpm, denominator), change: 0 }];
  const known = cache.get(list);
  if (known && known.denominator === denominator) return known.segments;

  const all = list.flatMap((c, change) => [{ beat: c.beat, bpm: c.bpm, change }, ...(c.ramp ? (c.steps ?? []) : []).map((s) => ({ beat: s.beat, bpm: s.bpm, change }))]);
  const valid = all.filter((c) => Number.isFinite(c.beat) && Number.isFinite(c.bpm) && c.bpm > 0 && c.beat >= 0);
  valid.sort((a, b) => a.beat - b.beat);
  const firstBpm = valid[0]?.bpm ?? g.bpm;
  const segments: TempoSegment[] = [{ beat: 0, time: 0, bpm: firstBpm, secondsPerBeat: secondsPerBeatAt(firstBpm, denominator), change: valid[0]?.change ?? 0 }];
  for (const c of valid) {
    const last = segments[segments.length - 1];
    if (c.beat <= last.beat) {
      // The first entry (beat 0), or a duplicate: the later one wins, as in the engine.
      last.bpm = c.bpm;
      last.change = c.change;
      last.secondsPerBeat = secondsPerBeatAt(c.bpm, denominator);
      continue;
    }
    segments.push({
      beat: c.beat,
      time: last.time + (c.beat - last.beat) * last.secondsPerBeat,
      bpm: c.bpm,
      secondsPerBeat: secondsPerBeatAt(c.bpm, denominator),
      change: c.change,
    });
  }
  cache.set(list, { denominator, segments });
  return segments;
}

/** A tempo change on the lane: where it is, and whether it glides to the next one. */
export type TempoPoint = TempoSegment & { ramp: boolean };

/** The song's tempo changes, first at beat 0: the segments without a glide's steps. */
export function tempoPoints(g: Grid): TempoPoint[] {
  const segments = tempoSegments(g);
  const points = segments.filter((s, i) => i === 0 || s.change !== segments[i - 1].change);
  return points.map((s, i) => ({ ...s, ramp: i + 1 < points.length && !!g.tempos?.[s.change]?.ramp }));
}

/** How long a beat lasts, on average, on the way from one tempo to the next `beats` later: gliding
    evenly in tempo, that average doesn't depend on how many beats it takes. */
export function averageBeatSeconds(from: TempoSegment, toBpm: number): number {
  const ratio = toBpm / from.bpm;
  return Math.abs(ratio - 1) < 1e-6 ? from.secondsPerBeat : (from.secondsPerBeat * Math.log(ratio)) / (ratio - 1);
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
/** Seconds per bar at the start (the song's own time signature and first tempo). */
export const barSeconds = (g: Grid) => beatSeconds(g) * meterSegments(g)[0].numerator;

/** True when the song has tempo changes after its start. */
export const hasTempoChanges = (g: Grid) => tempoSegments(g).length > 1;

/** The shortest beat anywhere in the song (its fastest tempo), in seconds. */
export const shortestBeatSeconds = (g: Grid) => Math.min(...tempoSegments(g).map((s) => s.secondsPerBeat));

/** "12.3.2": bar.beat.sixteenth, 1-based, like most DAWs. */
export function formatBars(seconds: number, g: Grid): string {
  const totalBeats = Math.max(0, beatAt(g, Math.max(0, seconds))) + 1e-9;
  const at = barAt(g, totalBeats);
  const sixteenth = Math.floor((at.beatInBar % 1) * 4 + 1e-9) + 1;
  return `${at.bar}.${Math.floor(at.beatInBar + 1e-9) + 1}.${Math.min(4, sixteenth)}`;
}

/** "1:05.250" */
export function formatClock(seconds: number): string {
  // Round to the millisecond first, so a time just before a minute reads 1:00.000, not 0:60.000.
  const ms = Math.round(Math.max(0, seconds) * 1000);
  const minutes = Math.floor(ms / 60000);
  const rest = (ms - minutes * 60000) / 1000;
  return `${minutes}:${rest.toFixed(3).padStart(6, "0")}`;
}

/** A grid step: a whole number of beats (or a quarter or half beat) on the song's tempo map, or,
    with `bars`, that many whole bars (bars can differ in length once the meter changes). */
export type Step = { beats: number; grid: Grid; bars?: number };

/**
 * The grid step to snap to at this zoom: the finest of bar / beat / half / quarter beat whose
 * lines are still at least `minPx` apart, at the song's fastest tempo (so the lines never crowd).
 */
export function snapStep(g: Grid, pxPerSecond: number, minPx = 14): Step {
  const beat = shortestBeatSeconds(g);
  for (const beats of [1 / 4, 1 / 2, 1]) if (beats * beat * pxPerSecond >= minPx) return { beats, grid: g };
  // Bars, or whole multiples of them when zoomed far out (the shortest bar sets the spacing).
  const shortestBar = Math.min(...meterSegments(g).map((m) => m.numerator));
  let bars = 1;
  while (bars * shortestBar * beat * pxPerSecond < minPx) bars *= 2;
  return { beats: bars * meterSegments(g)[0].numerator, grid: g, bars };
}

/** A step of whole bars: the bar line (a multiple of `bars` from bar 1) nearest to a beat. */
function nearestBarBeat(g: Grid, beat: number, bars: number): number {
  const at = barAt(g, beat);
  const lower = Math.floor((at.bar - 1) / bars) * bars + 1;
  const a = beatOfBar(g, lower);
  const b = beatOfBar(g, lower + bars);
  return beat - a <= b - beat ? a : b;
}

/** The time on the grid nearest to `seconds` (never before the start). */
export function snap(seconds: number, step: Step): number {
  const beat = beatAt(step.grid, Math.max(0, seconds));
  if (step.bars) return Math.max(0, secondsAt(step.grid, nearestBarBeat(step.grid, beat, step.bars)));
  return Math.max(0, secondsAt(step.grid, Math.round(beat / step.beats) * step.beats));
}

/** The time a whole number of steps before (negative) or after a time already on the grid. */
export function stepFrom(seconds: number, steps: number, step: Step): number {
  if (step.bars) {
    const beat = nearestBarBeat(step.grid, beatAt(step.grid, Math.max(0, seconds)), step.bars);
    const bar = barAt(step.grid, beat).bar;
    return Math.max(0, secondsAt(step.grid, beatOfBar(step.grid, Math.max(1, bar + steps * step.bars))));
  }
  const beat = Math.round(beatAt(step.grid, Math.max(0, seconds)) / step.beats) * step.beats;
  return Math.max(0, secondsAt(step.grid, beat + steps * step.beats));
}

/** Bar lines between two times, every `everyBars` bars from bar 1: for ruler numbers. */
export function barLines(g: Grid, from: number, to: number, everyBars = 1): { time: number; beat: number; bar: number }[] {
  const out: { time: number; beat: number; bar: number }[] = [];
  const firstBar = barAt(g, beatAt(g, Math.max(0, from))).bar;
  let bar = Math.max(1, Math.ceil((firstBar - 1) / everyBars) * everyBars + 1);
  for (; out.length < 20000; bar += everyBars) {
    const beat = beatOfBar(g, bar);
    const time = secondsAt(g, beat);
    if (time > to) break;
    if (time >= from - 1e-9) out.push({ time, beat, bar });
  }
  return out;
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
    out.push({ time, beat, bar: barAt(g, beat).beatInBar < 1e-6 });
  }
  return out;
}

/**
 * The bar and beat lines behind the lanes, as CSS mask layers (one pair per tempo segment, each
 * a repeating gradient clipped to its stretch of the song, phased so lines fall on the beats).
 * Bar lines are opaque in the mask, beat lines 40%: the lane's line colour sets the rest.
 */
export function gridMask(g: Grid, pxPerSecond: number, width: number): { image: string; size: string; position: string } {
  const tempos = tempoSegments(g);
  const meters = meterSegments(g);
  // Pieces of the song with one tempo and one meter: split at every change of either.
  const starts = [...new Set([...tempos.map((t) => t.beat), ...meters.map((m) => m.beat)])].sort((a, b) => a - b);
  const images: string[] = [];
  const sizes: string[] = [];
  const positions: string[] = [];
  const px = (n: number) => `${Math.round(n * 1000) / 1000}px`;
  starts.forEach((beat, i) => {
    const x0 = secondsAt(g, beat) * pxPerSecond;
    const x1 = i + 1 < starts.length ? secondsAt(g, starts[i + 1]) * pxPerSecond : width;
    if (x1 <= x0) return;
    const beatPx = segmentAtBeat(tempos, beat).secondsPerBeat * pxPerSecond;
    const meter = meterAtBeat(meters, beat);
    const perBar = meter.numerator;
    const nextBar = meter.beat + Math.ceil((beat - meter.beat) / perBar - 1e-9) * perBar;
    for (const [period, phase, alpha] of [
      [beatPx * perBar, (nextBar - beat) * beatPx, 1],
      [beatPx, (Math.ceil(beat - 1e-9) - beat) * beatPx, 0.4],
    ] as const) {
      // No line in this piece (a step of a glide is a quarter of a beat).
      if (phase > x1 - x0 - 1e-6) continue;
      const line = `rgb(0 0 0 / ${alpha})`;
      // Stops from (phase - period) to phase: one period, so the lines repeat at phase + k * period.
      images.push(`repeating-linear-gradient(to right, ${line} ${px(phase - period)}, ${line} ${px(phase - period + 1)}, transparent ${px(phase - period + 1)}, transparent ${px(phase)})`);
      sizes.push(`${px(x1 - x0)} 100%`);
      positions.push(`${px(x0)} 0`);
    }
  });
  return { image: images.join(", "), size: sizes.join(", "), position: positions.join(", ") };
}

/** The most beats a bar can have (the engine's tempo::maxNumerator). */
export const MAX_BEATS = 16;

/** "3/4" or "3": the top number, and the bottom one when typed. Null when it isn't one. */
export function parseSignature(text: string): { numerator: number; denominator?: number } | null {
  const m = /^\s*(\d{1,2})\s*(?:\/\s*(\d{1,2}))?\s*$/.exec(text);
  if (!m) return null;
  const numerator = Number(m[1]);
  const denominator = m[2] === undefined ? undefined : Number(m[2]);
  if (numerator < 1 || numerator > MAX_BEATS) return null;
  if (denominator !== undefined && ![2, 4, 8, 16].includes(denominator)) return null;
  return { numerator, denominator };
}
