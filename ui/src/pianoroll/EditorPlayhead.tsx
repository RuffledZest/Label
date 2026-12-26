import { useEffect, useRef } from "react";
import { movePlayhead } from "../state/playheadMotion";
import { transport } from "../state/transport";

type Props = {
  /** Timeline seconds to x in the editor's canvas (keyboard column included). */
  xOf: (seconds: number) => number;
  height: number;
  scroller: React.RefObject<HTMLDivElement | null>;
  /** The keyboard column, which covers the left edge of the scrolled view. */
  insetLeft: number;
};

/**
 * The playhead in the note editor: the same position as the arrangement's (moved from
 * the transport store, not through React), paging the view along while playing.
 */
export function EditorPlayhead({ xOf, height, scroller, insetLeft }: Props) {
  const ref = useRef<HTMLDivElement>(null);

  useEffect(
    () =>
      movePlayhead(ref.current!, transport, xOf, (x) => {
        const s = scroller.current;
        if (!s) return;
        const left = s.scrollLeft + insetLeft;
        const right = s.scrollLeft + s.clientWidth - 24;
        if (x > right || x < left) s.scrollLeft = Math.max(0, x - insetLeft - 24);
      }),
    [xOf, scroller, insetLeft],
  );

  return <div ref={ref} className="pr-playhead" style={{ height }} aria-hidden="true" />;
}
