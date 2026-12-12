// Waveform overviews computed by the engine (engine/daw/PeakCache.h for the format).

import { backend } from "../settings/system";

export type Peaks = {
  sampleRate: number;
  samplesPerBin: number;
  bins: number;
  /** min, max, min, max, ... */
  data: Float32Array;
};

const cache = new Map<string, Promise<Peaks | null>>();
const RESOURCE_ROOT = `${backend}peaks/`;

export function loadPeaks(key: string): Promise<Peaks | null> {
  let entry = cache.get(key);
  if (!entry) {
    entry = fetch(`${RESOURCE_ROOT}${key}.bin`)
      .then((r) => (r.ok ? r.arrayBuffer() : null))
      .then((buffer) => {
        if (!buffer) return null;
        const all = new Float32Array(buffer);
        if (all[0] !== 1) return null;
        return { sampleRate: all[1], samplesPerBin: all[2], bins: all[3], data: all.subarray(4) };
      })
      .catch(() => null);
    // Don't cache failures, so a retry after "ready" works.
    entry.then((p) => p || cache.delete(key));
    cache.set(key, entry);
  }
  return entry;
}

/**
 * Draws the part of the source between `fromSec` and `toSec` across the canvas width.
 * Each pixel column shows the min/max of all bins it covers.
 */
export function drawPeaks(canvas: HTMLCanvasElement, peaks: Peaks, fromSec: number, toSec: number, colour: string, scale = 1) {
  const ctx = prepareCanvas(canvas);
  if (!ctx) return;
  drawPeaksSpan(ctx, peaks, fromSec, toSec, 0, canvas.width, colour, scale);
}

/** Sizes a canvas to its CSS box (device pixels) and clears it. */
export function prepareCanvas(canvas: HTMLCanvasElement) {
  const dpr = window.devicePixelRatio || 1;
  const width = Math.max(1, Math.round(canvas.clientWidth * dpr));
  const height = Math.max(1, Math.round(canvas.clientHeight * dpr));
  if (canvas.width !== width) canvas.width = width;
  if (canvas.height !== height) canvas.height = height;
  const ctx = canvas.getContext("2d");
  ctx?.clearRect(0, 0, width, height);
  return ctx;
}

/** Draws the source from `fromSec` to `toSec` between canvas columns x0 and x1 (device pixels). */
export function drawPeaksSpan(ctx: CanvasRenderingContext2D, peaks: Peaks, fromSec: number, toSec: number, x0: number, x1: number, colour: string, scale = 1) {
  const height = ctx.canvas.height;
  const width = x1 - x0;
  if (width <= 0) return;
  ctx.fillStyle = colour;

  const binsPerSecond = peaks.sampleRate / peaks.samplesPerBin;
  const binsPerPx = ((toSec - fromSec) * binsPerSecond) / width;
  const mid = height / 2;

  for (let x = Math.max(0, Math.floor(x0)); x < Math.min(ctx.canvas.width, Math.ceil(x1)); x++) {
    const first = Math.floor(fromSec * binsPerSecond + (x - x0) * binsPerPx);
    const last = Math.max(first + 1, Math.floor(fromSec * binsPerSecond + (x - x0 + 1) * binsPerPx));
    if (first >= peaks.bins) break;
    if (last <= 0) continue;
    let lo = 0;
    let hi = 0;
    for (let b = Math.max(0, first); b < Math.min(last, peaks.bins); b++) {
      lo = Math.min(lo, peaks.data[b * 2]);
      hi = Math.max(hi, peaks.data[b * 2 + 1]);
    }
    // Clip gain scales the drawing (a clipped peak stops at the edge).
    const top = mid - Math.min(1, hi * scale) * mid;
    const bottom = mid - Math.max(-1, lo * scale) * mid;
    ctx.fillRect(x, top, 1, Math.max(1, bottom - top));
  }
}
