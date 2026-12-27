import { useEffect, useRef } from "react";
import { useFollowing } from "../state/FollowButton";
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
  const { follow, stopped, button } = useFollowing(scroller, headerWidth);

  useEffect(
    () =>
      // Pages forward when the playhead reaches the right edge, like most DAWs.
      movePlayhead(ref.current!, transport, (seconds) => seconds * pxPerSecond, follow, stopped),
    [pxPerSecond, follow, stopped],
  );

  return (
    <>
      <div ref={ref} className="playhead" aria-hidden="true" />
      {button}
    </>
  );
}
