import type { AudioClipState, WarpMarker } from "../bridge/protocol";

/**
 * Warp markers on an audio clip (time and pitch step 5; the engine's daw/WarpMarkers). A marker
 * pins the file's moment `source` to `at` in the clip's own time (seconds at the clip's own tempo,
 * before the song's is followed; `at` equals `source` where nothing is warped). The file's start
 * and end are fixed ends. Between two markers the file plays at one speed.
 *
 * On screen, the clip's own time `u` sits at x = (u / speed - offset) * pxPerSecond in the clip,
 * as its waveform always has (`speed`: seconds of file per second on the timeline).
 */

/** The speeds a stretch between two markers can play at (the engine refuses to go further). */
export const MIN_WARP_SPEED = 0.25;
export const MAX_WARP_SPEED = 4;

/** The clip's markers with the file's fixed start and end. */
export function warpPoints(clip: Pick<AudioClipState, "warp" | "sourceLength">): WarpMarker[] {
  return [{ source: 0, at: 0 }, ...clip.warp, { source: clip.sourceLength, at: clip.sourceLength }];
}

/** Between which two points `value` lies (by `key`), clamped to the first and last stretch. */
function stretchOf(points: WarpMarker[], key: "source" | "at", value: number) {
  let i = 1;
  while (i < points.length - 1 && points[i][key] < value) i++;
  return [points[i - 1], points[i]] as const;
}

/** The file's moment that plays at the clip's own time `at` (beyond the ends, as recorded). */
export function sourceAt(points: WarpMarker[], at: number) {
  const [a, b] = stretchOf(points, "at", at);
  if (at <= points[0].at || at >= points[points.length - 1].at || b.at === a.at) return at - points[0].at + points[0].source;
  return a.source + ((at - a.at) * (b.source - a.source)) / (b.at - a.at);
}

/** Where the file's moment `source` plays in the clip's own time. */
export function atOfSource(points: WarpMarker[], source: number) {
  const [a, b] = stretchOf(points, "source", source);
  if (b.source === a.source) return a.at;
  return a.at + ((source - a.source) * (b.at - a.at)) / (b.source - a.source);
}

/** The clip's own time at `x` pixels into the clip. */
export function ownTimeAtX(clip: Pick<AudioClipState, "offset" | "speed">, x: number, pxPerSecond: number) {
  return (clip.offset + x / pxPerSecond) * clip.speed;
}

/** Pixels into the clip where its own time `at` is drawn. */
export function xOfOwnTime(clip: Pick<AudioClipState, "offset" | "speed">, at: number, pxPerSecond: number) {
  return (at / clip.speed - clip.offset) * pxPerSecond;
}

/** Where marker `index` (of `clip.warp`) can go: between its neighbours, no stretch on either side
 *  slower than MIN_WARP_SPEED or faster than MAX_WARP_SPEED. */
export function moveLimits(points: WarpMarker[], index: number): [number, number] {
  const before = points[index];
  const marker = points[index + 1];
  const after = points[index + 2];
  const sourceBefore = marker.source - before.source;
  const sourceAfter = after.source - marker.source;
  const lo = Math.max(before.at + sourceBefore / MAX_WARP_SPEED, after.at - sourceAfter / MIN_WARP_SPEED);
  const hi = Math.min(before.at + sourceBefore / MIN_WARP_SPEED, after.at - sourceAfter / MAX_WARP_SPEED);
  return lo <= hi ? [lo, hi] : [marker.at, marker.at];
}

/** The points with marker `index` moved to `at` (kept within moveLimits): a drag's preview. */
export function movedPoints(points: WarpMarker[], index: number, at: number): WarpMarker[] {
  const [lo, hi] = moveLimits(points, index);
  return points.map((p, i) => (i === index + 1 ? { ...p, at: Math.min(hi, Math.max(lo, at)) } : p));
}

/** The stretches of the file drawn over the clip's own time from `from` to `to`: each a range of
 *  own time and the file's range played over it, in order. */
export function warpSpans(points: WarpMarker[], from: number, to: number) {
  const spans: { atFrom: number; atTo: number; sourceFrom: number; sourceTo: number }[] = [];
  const cuts = [from, ...points.map((p) => p.at).filter((t) => t > from && t < to), to];
  for (let i = 0; i + 1 < cuts.length; i++) {
    const atFrom = cuts[i];
    const atTo = cuts[i + 1];
    if (atTo <= atFrom) continue;
    spans.push({ atFrom, atTo, sourceFrom: sourceAt(points, atFrom), sourceTo: sourceAt(points, atTo) });
  }
  return spans;
}

/** Two markers closer than this in the file can't be (the engine's minimum gap), nor one this
 *  close to the file's start or end. */
export const MIN_WARP_GAP = 0.01;

/** Offered hits closer than this on screen show as one (the first), so a zoomed-out clip isn't a
 *  wall of marks; nor is one offered this close to a marker. */
export const MIN_OFFER_PX = 8;

/** The hits found in the clip's file (`times`, seconds in the file, in order) to offer as warp
 *  markers: each with `x`, pixels into the clip where it plays now. Left out: hits outside the
 *  clip's visible part, where a marker can't go, and those too close to a marker or the hit before. */
export function warpOffers(
  clip: Pick<AudioClipState, "warp" | "sourceLength" | "offset" | "speed">,
  times: number[],
  pxPerSecond: number,
  width: number,
) {
  const points = warpPoints(clip);
  const markerXs = clip.warp.map((m) => xOfOwnTime(clip, m.at, pxPerSecond));
  const offers: { source: number; x: number }[] = [];
  let lastX = -Infinity;
  for (const source of times) {
    if (source < MIN_WARP_GAP || source > clip.sourceLength - MIN_WARP_GAP) continue;
    if (clip.warp.some((m) => Math.abs(m.source - source) < MIN_WARP_GAP)) continue;
    const x = xOfOwnTime(clip, atOfSource(points, source), pxPerSecond);
    if (x < 0 || x > width || x - lastX < MIN_OFFER_PX) continue;
    if (markerXs.some((m) => Math.abs(m - x) < MIN_OFFER_PX)) continue;
    offers.push({ source, x });
    lastX = x;
  }
  return offers;
}
