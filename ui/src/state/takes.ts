// Takes while they record. Each transport tick brings the waveform points added since the last
// one; they collect here (outside React state, like the playhead) and the lanes draw them.

import { on } from "../bridge/client";

export type RecordingTake = {
  start: number;
  length: number;
  /** 20 points a second, each the loudest level (0..1) in its 50 ms. */
  peaks: number[];
};

export const POINTS_PER_SECOND = 20;

const live = new Map<string, RecordingTake>();
const listeners = new Set<() => void>();

on("transport.tick", (tick) => {
  if (!tick.recording) {
    if (live.size) {
      live.clear();
      listeners.forEach((fn) => fn());
    }
    return;
  }

  for (const update of tick.takes ?? []) {
    let take = live.get(update.track);
    if (!take) live.set(update.track, (take = { start: update.start, length: 0, peaks: [] }));
    take.start = update.start;
    take.length = update.length;
    update.peaks.forEach((p, i) => (take.peaks[update.from + i] = p));
  }

  listeners.forEach((fn) => fn());
});

export const takes = {
  /** The take recording into a track, if any. */
  get: (trackId: string) => live.get(trackId),
  subscribe(fn: () => void) {
    listeners.add(fn);
    return () => void listeners.delete(fn);
  },
};
