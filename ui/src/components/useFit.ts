import { useLayoutEffect, useState, type RefObject } from "react";
import { firstFit } from "./fit";

/**
 * Keeps a one-line toolbar inside its width. The toolbar's data-fit is the first of the levels
 * 0..max at which nothing sticks out (0: everything at full size; the CSS says what each level
 * gives up). Measured, not a list of window widths, so it also holds for longer labels, another
 * language or a bigger font. Checked before the frame is drawn, whenever the bar or something in
 * it changes size, or something is added to it or taken away. Returns the level, for what is drawn
 * differently at it (a More menu's list).
 */
export function useFit(ref: RefObject<HTMLElement | null>, max: number): number {
  const [level, setLevel] = useState(0);
  useLayoutEffect(() => {
    const bar = ref.current;
    if (!bar) return;
    const fit = () =>
      setLevel(
        firstFit(max, (level) => {
          bar.dataset.fit = String(level);
          return bar.scrollWidth <= bar.clientWidth;
        }),
      );
    fit();
    const sizes = new ResizeObserver(fit);
    const watch = () => {
      sizes.observe(bar);
      for (const child of bar.children) sizes.observe(child);
    };
    watch();
    const parts = new MutationObserver(() => {
      sizes.disconnect();
      watch(); // reports each size once more, so it fits again
    });
    parts.observe(bar, { childList: true });
    return () => {
      sizes.disconnect();
      parts.disconnect();
    };
  }, [ref, max]);
  return level;
}
