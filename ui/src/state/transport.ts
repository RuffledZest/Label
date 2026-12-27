// Live transport values (playhead, meters) arrive ~30×/s. They live in this small
// store instead of React state so the playhead and meters can update every frame
// without re-rendering the arrange view.

import { useSyncExternalStore } from "react";
import { on } from "../bridge/client";
import type { Loudness } from "../bridge/protocol";

export type TransportSnapshot = {
  playing: boolean;
  position: number;
  /** performance.now() of the last update, for smooth interpolation between ticks. */
  at: number;
  peakDb: [number, number];
  /** Per-track peaks in dB, by track id. */
  levels: Record<string, [number, number]>;
  /** How far each compressor, limiter, gate and de-esser turned the sound down, in dB, by its id. */
  reduction?: Record<string, number>;
  /** While playing: automated parameters' values, by automation key. */
  automation: Record<string, number>;
  /** A note came in on the MIDI input since the last tick (the status bar's MIDI light). */
  midiIn?: boolean;
  /** Live loudness of the output (mixing step 5). */
  loudness?: Loudness;
};

let current: TransportSnapshot = { playing: false, position: 0, at: 0, peakDb: [-100, -100], levels: {}, automation: {} };
const frameListeners = new Set<(t: TransportSnapshot) => void>();
const playingListeners = new Set<() => void>();
const movedListeners = new Set<() => void>();

function update(next: Omit<TransportSnapshot, "at">) {
  const wasPlaying = current.playing;
  current = { ...next, at: performance.now() };
  frameListeners.forEach((fn) => fn(current));
  if (wasPlaying !== current.playing) playingListeners.forEach((fn) => fn());
}

on("transport.tick", (t) => update({ ...t, levels: t.levels ?? {}, automation: t.automation ?? {} }));

export const transport = {
  get: () => current,

  /** Estimated playhead now: last tick plus elapsed time while playing. */
  positionNow(): number {
    return current.playing ? current.position + (performance.now() - current.at) / 1000 : current.position;
  },

  /** Called on every tick. */
  subscribe(fn: (t: TransportSnapshot) => void) {
    frameListeners.add(fn);
    return () => void frameListeners.delete(fn);
  },

  /** For seeks and stops the UI initiates: show the result before the engine's next tick. */
  setLocal(patch: Partial<Omit<TransportSnapshot, "at">>) {
    if (patch.position !== undefined) movedListeners.forEach((fn) => fn());
    update({ ...current, ...patch });
  },

  /** Called when the user moves the playhead (not when the song loops), and when the song starts playing. */
  subscribeToMoves(fn: () => void) {
    let playing = current.playing;
    const onPlaying = () => {
      if (current.playing && !playing) fn();
      playing = current.playing;
    };
    movedListeners.add(fn);
    playingListeners.add(onPlaying);
    return () => {
      movedListeners.delete(fn);
      playingListeners.delete(onPlaying);
    };
  },
};

/** React hook for the one transport value the layout needs: are we playing? */
export function useIsPlaying(): boolean {
  return useSyncExternalStore(
    (fn) => {
      playingListeners.add(fn);
      return () => void playingListeners.delete(fn);
    },
    () => current.playing,
  );
}
