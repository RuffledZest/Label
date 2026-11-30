// What a vocal track sang, as the engine rendered it: the pitch lines and waveform the
// Vocal Editor draws (engine/vocal/core/VocalRenderer.h, TrackRenderer::getView, for the format).

import { useEffect, useState } from "react";
import { backend } from "../settings/system";

export const FRAME_SECONDS = 0.005;

/** One rendered phrase. data: per frame, base pitch, sung pitch (MIDI note numbers),
    waveform min, max. Frame k is at start + k * FRAME_SECONDS (timeline seconds). */
export type VocalPhrase = { start: number; frames: number; data: Float32Array };
export type VocalView = VocalPhrase[];

const RESOURCE_ROOT = `${backend}vocal/`;
const cache = new Map<string, Promise<VocalView | null>>();

export function parseVocalView(buffer: ArrayBuffer): VocalView | null {
  const all = new Float32Array(buffer);
  if (all.length < 2 || all[0] !== 1) return null;
  const phrases: VocalView = [];
  let at = 2;
  for (let i = 0; i < all[1] && at + 2 <= all.length; i++) {
    const start = all[at];
    const frames = all[at + 1];
    phrases.push({ start, frames, data: all.subarray(at + 2, at + 2 + frames * 4) });
    at += 2 + frames * 4;
  }
  return phrases;
}

export function loadVocalView(key: string): Promise<VocalView | null> {
  let entry = cache.get(key);
  if (!entry) {
    entry = fetch(`${RESOURCE_ROOT}${key}.bin`)
      .then((r) => (r.ok ? r.arrayBuffer() : null))
      .then((buffer) => (buffer ? parseVocalView(buffer) : null))
      .catch(() => null);
    cache.set(key, entry);
    // A track's views replace each other: keep only the latest few.
    if (cache.size > 12) cache.delete(cache.keys().next().value!);
  }
  return entry;
}

/** The track's rendered view. While a newer one loads, the previous one stays (no flicker). */
export function useVocalView(key: string | undefined): VocalView | null {
  const [view, setView] = useState<VocalView | null>(null);
  useEffect(() => {
    if (!key) return setView(null);
    let cancelled = false;
    loadVocalView(key).then((v) => {
      if (!cancelled && v) setView(v);
    });
    return () => {
      cancelled = true;
    };
  }, [key]);
  return view;
}

/** The automatic pitch line at a timeline time, or null where nothing is sung. */
export function basePitchAt(view: VocalView, time: number): number | null {
  for (const p of view) {
    const k = Math.round((time - p.start) / FRAME_SECONDS);
    if (k >= 0 && k < p.frames) return p.data[k * 4];
  }
  return null;
}
