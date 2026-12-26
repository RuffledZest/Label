import { useEffect, useRef } from "react";
import { movePlayhead } from "../state/playheadMotion";
import { transport } from "../state/transport";

type Props = {
  pxPerSecond: number;
  /** The scroll container, so the view can follow the playhead while playing. */
  scroller: React.RefObject<HTMLDivElement | null>;
  headerWidth: number;
};

/**
 * The playhead line. It follows the transport store and moves smoothly between the engine's
 * ~30 Hz ticks (state/playheadMotion.ts), never through React state.
 */
export function Playhead({ pxPerSecond, scroller, headerWidth }: Props) {
  const ref = useRef<HTMLDivElement>(null);

  useEffect(
    () =>
      movePlayhead(ref.current!, transport, (seconds) => seconds * pxPerSecond, (x) => {
        // Page forward when the playhead reaches the right edge, like most DAWs.
        const s = scroller.current;
        if (!s) return;
        const visibleWidth = s.clientWidth - headerWidth;
        if (x > s.scrollLeft + visibleWidth - 24 || x < s.scrollLeft) s.scrollLeft = Math.max(0, x - 24);
      }),
    [pxPerSecond, scroller, headerWidth],
  );

  return <div ref={ref} className="playhead" aria-hidden="true" />;
}
