// The track sizes in order, and stepping between them. No React here, so tests can run it anywhere
// (trackHeight.ts keeps the user's choice and asks the engine for it).
import { TRACK_HEIGHTS, type TrackSize } from "./layout.ts";

const SIZES = Object.keys(TRACK_HEIGHTS) as TrackSize[];

export const isTrackSize = (v: unknown): v is TrackSize => SIZES.includes(v as TrackSize);

/** One size taller (1) or lower (-1); the ends stay. */
export const nextTrackSize = (from: TrackSize, by: 1 | -1): TrackSize => SIZES[Math.min(SIZES.length - 1, Math.max(0, SIZES.indexOf(from) + by))];
