// Tap tempo's maths, apart from what draws it, so it can be tested without React.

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
