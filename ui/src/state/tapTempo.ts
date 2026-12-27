/** A gap this long starts a new count (slower than 27 taps a minute). */
const PAUSE_MS = 2200;

/** The taps with one more at `now`. A pause, or a gap far off the others (another tempo, a missed
    beat), starts again from this one. */
export function addTap(taps: readonly number[], now: number): number[] {
  const last = taps.at(-1);
  if (last === undefined) return [now];
  const gap = now - last;
  if (gap > PAUSE_MS) return [now];
  if (taps.length > 1) {
    const usual = (last - taps[0]) / (taps.length - 1);
    if (gap > usual * 1.8 || gap < usual * 0.55) return [now];
  }
  return [...taps.slice(-15), now];
}

/** Taps a minute, or null before the second one. */
export function tapsPerMinute(taps: readonly number[]): number | null {
  if (taps.length < 2) return null;
  const gap = (taps[taps.length - 1] - taps[0]) / (taps.length - 1);
  return gap > 0 ? 60000 / gap : null;
}

let taps: number[] = [];
let shown: number | null = null;
let counting = false;
let timer: ReturnType<typeof setTimeout> | undefined;
const listeners = new Set<() => void>();
const show = (bpm: number | null) => {
  shown = bpm;
  counting = taps.length > 0;
  listeners.forEach((l) => l());
};

/**
 * One tap. The tempo shows from the second on, and is set once the tapping stops: one undo step,
 * and the song isn't changing speed under the hand. `perBeat` is BPM for one tap a minute (a beat
 * of 6/8 is an eighth note); whole numbers, as nobody taps closer than that.
 */
export function tapTempo(perBeat: number, set: (bpm: number) => Promise<unknown>) {
  taps = addTap(taps, performance.now());
  const rate = tapsPerMinute(taps);
  const bpm = rate === null ? null : Math.min(999, Math.max(20, Math.round(rate * perBeat)));
  show(bpm);
  clearTimeout(timer);
  if (bpm === null) {
    timer = setTimeout(cancelTaps, PAUSE_MS); // one tap, and no more came
    return;
  }
  timer = setTimeout(async () => {
    taps = [];
    await set(bpm);
    if (taps.length === 0) show(null);
  }, Math.max(600, (60000 / rate!) * 1.5));
}

/** Forgets the taps so far; the song keeps its tempo. */
export function cancelTaps() {
  clearTimeout(timer);
  taps = [];
  if (shown !== null || counting) show(null);
}

/** The tempo tapped so far, while tapping (state/useTappedBpm draws it; no React here, so the
    maths can be tested without it). */
export const tappedBpm = () => shown;

/** From the first tap until the tempo is set (or the tapping given up). */
export const isTapping = () => counting;

/** Calls back when that changes. Returns a function that stops it. */
export function onTapped(listener: () => void) {
  listeners.add(listener);
  return () => void listeners.delete(listener);
}
