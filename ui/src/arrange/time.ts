// Timeline maths. M1 has one tempo and one time signature for the whole song.

export type Grid = { bpm: number; timeSignature: [number, number] };

/** Seconds per beat, where a beat is the time signature's denominator note. */
export const beatSeconds = ({ bpm, timeSignature }: Grid) => (60 / bpm) * (4 / timeSignature[1]);
export const barSeconds = (g: Grid) => beatSeconds(g) * g.timeSignature[0];

/** "12.3.2": bar.beat.sixteenth, 1-based, like most DAWs. */
export function formatBars(seconds: number, g: Grid): string {
  const beat = beatSeconds(g);
  const totalBeats = Math.max(0, seconds) / beat + 1e-9;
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

/**
 * The grid step to snap to at this zoom: the finest of bar / beat / half / quarter
 * beat whose lines are still at least `minPx` apart.
 */
export function snapStep(g: Grid, pxPerSecond: number, minPx = 14): number {
  const beat = beatSeconds(g);
  const candidates = [beat / 4, beat / 2, beat, barSeconds(g)];
  for (const step of candidates) if (step * pxPerSecond >= minPx) return step;
  // Very zoomed out: whole multiples of bars.
  let step = barSeconds(g);
  while (step * pxPerSecond < minPx) step *= 2;
  return step;
}

export const snap = (seconds: number, step: number) => Math.max(0, Math.round(seconds / step) * step);
