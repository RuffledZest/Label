// How tall a semitone's row is in the note editors, in pixels: taller where the notes carry words.
// Ctrl+Shift+scroll changes it, for as long as the window is open.
export const LOWEST_ROW = 10;
export const TALLEST_ROW = 36;

const heights = { notes: 14, vocal: 20 };

/** The height after scrolling the wheel by `delta` (down, positive: lower rows). */
export const zoomedRow = (from: number, delta: number) => Math.min(TALLEST_ROW, Math.max(LOWEST_ROW, from * Math.exp(-delta * 0.0015)));

export const rowHeights = {
  /** Whole pixels, so every row's line is as sharp. */
  get: (vocal: boolean) => Math.round(heights[vocal ? "vocal" : "notes"]),
  zoom(vocal: boolean, delta: number) {
    const kind = vocal ? "vocal" : "notes";
    heights[kind] = zoomedRow(heights[kind], delta);
    return Math.round(heights[kind]);
  },
};
