// How large the panels were made by dragging their edges, kept with the app's settings. A panel not
// in here has its size from styles.css.

/** Side panels' widths are in pixels; the others' heights in percent of the window's. */
export type Panel = "browser" | "assistant" | "editor" | "mixer" | "effects";
export type PanelSizes = Partial<Record<Panel, number>>;

const LIMITS: Record<Panel, [number, number]> = {
  browser: [180, 640],
  assistant: [240, 720],
  editor: [20, 85],
  mixer: [20, 85],
  effects: [20, 85],
};
export const PANELS = Object.keys(LIMITS) as Panel[];
export const isSide = (panel: Panel) => panel === "browser" || panel === "assistant";
export const limitsOf = (panel: Panel) => LIMITS[panel];

export function clampSize(panel: Panel, size: number): number {
  const [least, most] = LIMITS[panel];
  return Math.round(Math.min(most, Math.max(least, size)) * 10) / 10;
}

/** What was saved, without anything that isn't a panel's size (a settings file can be edited). */
export function readSizes(saved: unknown): PanelSizes {
  const sizes: PanelSizes = {};
  if (typeof saved !== "object" || saved === null) return sizes;
  for (const panel of PANELS) {
    const size = (saved as Record<string, unknown>)[panel];
    if (typeof size === "number" && Number.isFinite(size) && size > 0) sizes[panel] = clampSize(panel, size);
  }
  return sizes;
}

/** A panel's size as its edge is at `at` (pixels across or down the window; `end`: where the
    panel's other edge is). */
export function sizeAt(panel: Panel, at: number, end: number, windowHeight: number): number {
  return clampSize(panel, isSide(panel) ? Math.abs(end - at) : (100 * (end - at)) / windowHeight);
}

const cssSize = (panel: Panel, size: number) => (isSide(panel) ? `${size}px` : `${size}vh`);

/** The custom properties styles.css takes the sizes from. */
export const sizeStyle = (sizes: PanelSizes) => Object.fromEntries(PANELS.flatMap((p) => (sizes[p] === undefined ? [] : [[`--${p}-size`, cssSize(p, sizes[p])]])));

export const showSize = (shell: HTMLElement, panel: Panel, size: number | null) =>
  size === null ? shell.style.removeProperty(`--${panel}-size`) : shell.style.setProperty(`--${panel}-size`, cssSize(panel, size));
