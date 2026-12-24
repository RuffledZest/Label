import { useSyncExternalStore } from "react";
import { addTap, tapsPerMinute } from "./taps";

let taps: number[] = [];
let shown: number | null = null;
let timer: ReturnType<typeof setTimeout> | undefined;
const listeners = new Set<() => void>();
const show = (bpm: number | null) => {
  shown = bpm;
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
  if (bpm === null) return;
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
  if (shown !== null) show(null);
}

/** The tempo tapped so far, while tapping. */
export const useTappedBpm = () =>
  useSyncExternalStore(
    (l) => {
      listeners.add(l);
      return () => listeners.delete(l);
    },
    () => shown,
  );
