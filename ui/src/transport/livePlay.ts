import { useSyncExternalStore } from "react";
import type { TypingState } from "./typingKeys";

/** What plays notes live now, for the drum pads on screen (drums/DrumPads.tsx). */
export type LivePlay = {
  /** Musical typing's octave and velocity while it's on. */
  typing: TypingState | null;
  /** The notes its keys hold down. */
  held: readonly number[];
  /** The one track the MIDI input plays, or null when none or several do. */
  track: string | null;
};

let now: LivePlay = { typing: null, held: [], track: null };
const listeners = new Set<() => void>();

export function setLivePlay(change: Partial<LivePlay>) {
  now = { ...now, ...change };
  for (const listener of listeners) listener();
}

export function useLivePlay(): LivePlay {
  return useSyncExternalStore((listener) => {
    listeners.add(listener);
    return () => listeners.delete(listener);
  }, () => now);
}
