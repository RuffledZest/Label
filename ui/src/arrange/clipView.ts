/** The part of a clip that's drawn, in px from its left edge: what's on screen, and a margin (a long
    clip's canvas would pass the browser's size limit). `to` isn't past `from` when none of it is. */
export function visibleSlice(left: number, width: number, viewLeft: number, viewWidth: number) {
  const margin = 200;
  return { from: Math.max(0, viewLeft - margin - left), to: Math.min(width, viewLeft + viewWidth + margin - left) };
}

type Drawn = {
  clip: { start: number; length: number };
  preview: { start: number; length: number } | null;
  pxPerSecond: number;
  viewLeft: number;
  viewWidth: number;
};

const sliceOf = ({ clip, preview, pxPerSecond, viewLeft, viewWidth }: Drawn) => {
  const { start, length } = preview ?? clip;
  return visibleSlice(start * pxPerSecond, Math.max(2, length * pxPerSecond), viewLeft, viewWidth);
};

/** Whether a clip looks the same with these props, so it needn't be drawn again. The view moving
    matters only to the clips it cuts: one that stays wholly in it, or out of it, doesn't change. */
export function sameClip<P extends Drawn>(before: P, after: P): boolean {
  for (const key of new Set([...Object.keys(before), ...Object.keys(after)]) as Set<keyof P>)
    if (key !== "viewLeft" && key !== "viewWidth" && !Object.is(before[key], after[key])) return false;
  const a = sliceOf(before), b = sliceOf(after);
  return (a.to <= a.from && b.to <= b.from) || (a.from === b.from && a.to === b.to);
}
