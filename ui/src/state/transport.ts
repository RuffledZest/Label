// Live transport values (playhead, meters) arrive ~30×/s. They live in this small
// store instead of React state so the playhead and meters can update every frame
// without re-rendering the arrange view.

import { useSyncExternalStore } from "react";
import { on } from "../bridge/client";
import type { Loudness } from "../bridge/protocol";
import { heardAt, isWaiting, remember, type Moment } from "./heard";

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

/** How long the sound takes to the ear on this output, as measured (Calibrate, transport/DelayPanel). While
    the song plays, the playhead is that far behind the engine. */
let delayMs = 0;
let past: Moment[] = [current];

function update(next: Omit<TransportSnapshot, "at">, moved = false) {
  const wasPlaying = current.playing;
  current = { ...next, at: performance.now() };
  past = remember(past, current, delayMs, moved || !wasPlaying || !current.playing);
  frameListeners.forEach((fn) => fn(current));
  if (wasPlaying !== current.playing) playingListeners.forEach((fn) => fn());
}

on("transport.tick", (t) => update({ ...t, levels: t.levels ?? {}, automation: t.automation ?? {} }));

export const transport = {
  get: () => current,

  /** Estimated playhead now: last tick plus elapsed time while playing, less the output's measured delay. */
  positionNow(): number {
    return current.playing ? heardAt(past, delayMs, performance.now()) : current.position;
  },

  /** The song has started and its first sound is still on its way to the ear. */
  waiting: () => current.playing && isWaiting(past, delayMs, performance.now()),

  setDelay(ms: number) {
    delayMs = ms;
    past = [current];
  },

  /** For stopping: where the song is for the ear, when that isn't where the engine is. */
  heard: (): number | undefined => (current.playing && delayMs > 0 ? transport.positionNow() : undefined),

  /** Called on every tick. */
  subscribe(fn: (t: TransportSnapshot) => void) {
    frameListeners.add(fn);
    return () => void frameListeners.delete(fn);
  },

  /** For seeks and stops the UI initiates: show the result before the engine's next tick. */
  setLocal(patch: Partial<Omit<TransportSnapshot, "at">>) {
    if (patch.position !== undefined) movedListeners.forEach((fn) => fn());
    update({ ...current, ...patch }, patch.position !== undefined);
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
