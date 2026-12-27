import { useEffect, useRef } from "react";
import { useFollowing } from "../state/FollowButton";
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
  const { follow, stopped, button } = useFollowing(scroller, insetLeft);

  useEffect(
    () =>
      movePlayhead(ref.current!, transport, xOf, (x) => follow(x - insetLeft), (x) => stopped(x - insetLeft)),
    [xOf, insetLeft, follow, stopped],
  );

  return (
    <>
      <div ref={ref} className="pr-playhead" style={{ height }} aria-hidden="true" />
      {button}
    </>
  );
}
