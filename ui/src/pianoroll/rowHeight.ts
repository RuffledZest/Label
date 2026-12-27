// How tall a semitone's row is in the note editors, in pixels: taller where the notes carry words
// and for a drum kit, which has few of them.
// Ctrl+Shift+scroll changes it, for as long as the window is open.
export const LOWEST_ROW = 10;
export const TALLEST_ROW = 36;

const heights = { notes: 14, vocal: 20, drums: 20 };
export type RowKind = keyof typeof heights;

/** The height after scrolling the wheel by `delta` (down, positive: lower rows). */
export const zoomedRow = (from: number, delta: number) => Math.min(TALLEST_ROW, Math.max(LOWEST_ROW, from * Math.exp(-delta * 0.0015)));

let drumsChosen = false; // Ctrl+Shift+scroll was used on them
/** A drum kit's rows as tall as shows them all in `room` pixels, up to a comfortable size. The user's own
    choice of height stays. */
export function fitDrums(room: number, rows: number) {
  if (!drumsChosen) heights.drums = Math.min(22, Math.max(14, Math.floor(room / rows)));
  return rowHeights.get("drums");
}

export const rowHeights = {
  /** Whole pixels, so every row's line is as sharp. */
  get: (kind: RowKind) => Math.round(heights[kind]),
  zoom(kind: RowKind, delta: number) {
    if (kind === "drums") drumsChosen = true;
    heights[kind] = zoomedRow(heights[kind], delta);
    return Math.round(heights[kind]);
  },
};
