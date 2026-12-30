// Arrange view geometry, in CSS pixels. Mirrored as custom properties in arrange.css.
export const HEADER_WIDTH = 232;
export const RULER_HEIGHT = 28;
/** Under the ruler: the marker lane (MarkerLane.tsx), the tempo lane (TempoLane.tsx) and the
    time-signature lane (MeterLane.tsx). TEMPO_HEIGHT is the three together. */
export const MARKER_LANE_HEIGHT = 22;
export const TEMPO_LANE_HEIGHT = 22;
export const METER_LANE_HEIGHT = 20;
export const TEMPO_HEIGHT = MARKER_LANE_HEIGHT + TEMPO_LANE_HEIGHT + METER_LANE_HEIGHT;
/** A track's row, by the size the user chose (trackHeight.ts). Small is one line of controls. */
export const TRACK_HEIGHTS = { small: 34, medium: 56, large: 76 } as const;
export type TrackSize = keyof typeof TRACK_HEIGHTS;
export const DEFAULT_TRACK_SIZE: TrackSize = "medium";
export const TRACK_HEIGHT = TRACK_HEIGHTS[DEFAULT_TRACK_SIZE];

export const MIN_PX_PER_SECOND = 8;
export const MAX_PX_PER_SECOND = 1200;
export const DEFAULT_PX_PER_SECOND = 64;

/** Shortest clip a trim can produce, in seconds. */
export const MIN_CLIP_LENGTH = 0.02;

/** An open automation lane under its track. */
export const AUTOMATION_HEIGHT = 64;

/** Where each track's row starts (px from the top of the lanes) once automation lanes open
    under some of them, and the total height. */
export function trackRows(tracks: { automation?: { lanes: { shown: boolean }[] } }[], trackHeight: number = TRACK_HEIGHT) {
  const tops: number[] = [];
  let y = 0;
  for (const t of tracks) {
    tops.push(y);
    y += trackHeight + (t.automation?.lanes.filter((l) => l.shown).length ?? 0) * AUTOMATION_HEIGHT;
  }
  return { tops, total: y };
}

/** The track whose row (with its lanes) holds y; tracks.length below the last one. */
export function trackIndexAt(tops: number[], total: number, y: number): number {
  if (y >= total) return tops.length;
  let index = 0;
  while (index + 1 < tops.length && tops[index + 1] <= y) index++;
  return index;
}
