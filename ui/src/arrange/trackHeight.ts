// How tall the arrange view's tracks are: small fits the most on screen, large shows the most of each.
// The user's choice, kept with the app and not the song (engine: ui.setTrackHeight).
import { useSyncExternalStore } from "react";
import { isConnected, send } from "../bridge/client.ts";
import { DEFAULT_TRACK_SIZE, type TrackSize } from "./layout.ts";
import { isTrackSize, nextTrackSize } from "./trackHeightSizes.ts";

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

export const useTrackSize = () => useSyncExternalStore(subscribe, () => size);

export function setTrackSize(next: TrackSize) {
  show(next);
  void send({ type: "ui.setTrackHeight", size: next });
}

export const stepTrackSize = (by: 1 | -1) => setTrackSize(nextTrackSize(size, by));
