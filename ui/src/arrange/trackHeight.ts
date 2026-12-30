// How tall the arrange view's tracks are: small fits the most on screen, large shows the most of each.
// The user's choice, kept with the app and not the song (engine: ui.setTrackHeight).
import { useSyncExternalStore } from "react";
import { isConnected, send } from "../bridge/client.ts";
import { DEFAULT_TRACK_SIZE, TRACK_HEIGHTS, type TrackSize } from "./layout.ts";

const SIZES = Object.keys(TRACK_HEIGHTS) as TrackSize[];
let size: TrackSize = DEFAULT_TRACK_SIZE;
let asked = false;
const listeners = new Set<() => void>();

const show = (next: TrackSize) => {
  if (next === size) return;
  size = next;
  listeners.forEach((l) => l());
};

const subscribe = (listener: () => void) => {
  listeners.add(listener);
  if (!asked && isConnected()) {
    asked = true;
    void send({ type: "ui.getTrackHeight" }).then((r) => r.ok && isTrackSize(r.size) && show(r.size));
  }
  return () => void listeners.delete(listener);
};

export const isTrackSize = (v: unknown): v is TrackSize => SIZES.includes(v as TrackSize);
export const useTrackSize = () => useSyncExternalStore(subscribe, () => size);

export function setTrackSize(next: TrackSize) {
  show(next);
  void send({ type: "ui.setTrackHeight", size: next });
}

/** One size taller (1) or lower (-1); the ends stay. */
export const nextTrackSize = (from: TrackSize, by: 1 | -1): TrackSize => SIZES[Math.min(SIZES.length - 1, Math.max(0, SIZES.indexOf(from) + by))];
export const stepTrackSize = (by: 1 | -1) => setTrackSize(nextTrackSize(size, by));
