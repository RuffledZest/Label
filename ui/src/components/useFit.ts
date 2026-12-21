import { useLayoutEffect, type RefObject } from "react";
import { firstFit } from "./fit";

/**
 * Keeps a one-line toolbar inside its width. The toolbar's data-fit is the first of the levels
 * 0..max at which nothing sticks out (0: everything at full size; the CSS says what each level
 * gives up). Measured, not a list of window widths, so it also holds for longer labels, another
 * language or a bigger font. Checked before the frame is drawn, whenever the bar or something in
 * it changes size.
 */
export function useFit(ref: RefObject<HTMLElement | null>, max: number) {
  useLayoutEffect(() => {
    const bar = ref.current;
    if (!bar) return;
    const fit = () =>
      firstFit(max, (level) => {
        bar.dataset.fit = String(level);
        return bar.scrollWidth <= bar.clientWidth;
      });
    fit();
    const observer = new ResizeObserver(fit);
    observer.observe(bar);
    for (const child of bar.children) observer.observe(child);
    return () => observer.disconnect();
  }, [ref, max]);
}
