import { useEffect, useRef } from "react";
import { transport } from "../state/transport";

type Props = {
  pxPerSecond: number;
  /** The scroll container, so the view can follow the playhead while playing. */
  scroller: React.RefObject<HTMLDivElement | null>;
  headerWidth: number;
};

/**
 * The playhead line. Positioned every animation frame from the transport store
 * (interpolated between the engine's ~30 Hz ticks), never through React state.
 */
export function Playhead({ pxPerSecond, scroller, headerWidth }: Props) {
  const ref = useRef<HTMLDivElement>(null);

  useEffect(() => {
    let frame = 0;

    const place = () => {
      const x = transport.positionNow() * pxPerSecond;
      if (ref.current) ref.current.style.transform = `translateX(${x}px)`;

      // Page forward when the playhead reaches the right edge, like most DAWs.
      const s = scroller.current;
      if (s && transport.get().playing) {
        const visibleWidth = s.clientWidth - headerWidth;
        if (x > s.scrollLeft + visibleWidth - 24 || x < s.scrollLeft) s.scrollLeft = Math.max(0, x - 24);
      }
    };

    const loop = () => {
      place();
      frame = transport.get().playing ? requestAnimationFrame(loop) : 0;
    };

    place();
    if (transport.get().playing) frame = requestAnimationFrame(loop);

    const off = transport.subscribe((t) => {
      if (t.playing && !frame) frame = requestAnimationFrame(loop);
      if (!t.playing) place();
    });

    return () => {
      off();
      cancelAnimationFrame(frame);
    };
  }, [pxPerSecond, scroller, headerWidth]);

  return <div ref={ref} className="playhead" aria-hidden="true" />;
}
