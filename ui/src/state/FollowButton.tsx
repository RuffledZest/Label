import { useCallback, useEffect, useRef, useState } from "react";
import { createPortal } from "react-dom";
import { t } from "../i18n/i18n";
import { currentKeyOverrides } from "../keys/useKeyBindings";
import { keysFor } from "../keys/keymap";
import { followPlayhead, Following, onFollowPlayhead, shows, type View } from "./following";
import { transport } from "./transport";
import "./follow.css";

type Side = "left" | "right";
type Place = { side: Side; x: number; y: number };

/**
 * Moves a scrolled view along with the playhead while the song plays (state/following.ts), and offers to
 * follow it again once the user has scrolled away. `inset` is what covers the view's left edge (the track
 * headers, the keys). Returns what to call with the playhead's place in the lanes, and the button to draw.
 */
export function useFollowing(scroller: React.RefObject<HTMLDivElement | null>, inset: number) {
  const following = useRef(new Following());
  const playhead = useRef(0);
  const [place, setPlace] = useState<Place | null>(null);

  const viewOf = (s: HTMLElement): View => ({ left: s.scrollLeft, width: s.clientWidth - inset });

  const follow = useCallback((x: number) => {
    const s = scroller.current;
    if (!s) return;
    playhead.current = x;
    const view = viewOf(s);
    const end = s.scrollWidth - inset;
    const to = following.current.tick(x, view, end);
    if (to !== null) {
      s.scrollLeft = to;
      following.current.scrolledTo(s.scrollLeft);
    }
    const lost = following.current.away && !shows(view, x) && x >= 0 && x <= end;
    setPlace((now) => {
      if (!lost) return null;
      const side: Side = x < view.left ? "left" : "right";
      const r = s.getBoundingClientRect();
      const next = { side, x: side === "left" ? r.left + inset + 12 : r.left + s.clientWidth - 12, y: r.top + s.clientHeight - 12 };
      return now && now.side === next.side && now.x === next.x && now.y === next.y ? now : next;
    });
  }, [scroller, inset]);

  useEffect(() => {
    const s = scroller.current;
    if (!s) return;
    const now = following.current;
    // A drag in the lanes, or in the strips drawn along with them (an editor's volume, tension...).
    // Presses on the headers or the keys, and on the scrollbars, aren't drags of something in the view.
    const host = s.closest<HTMLElement>(".piano-roll") ?? s;
    const down = (e: PointerEvent) => {
      const r = s.getBoundingClientRect();
      const bar = e.target === s && (e.clientX > r.left + s.clientWidth || e.clientY > r.top + s.clientHeight);
      if (!bar && e.clientX >= r.left + inset && e.clientX <= r.left + s.clientWidth) now.hold(true);
    };
    const up = () => now.hold(false);
    const move = (e: PointerEvent) => e.buttons === 0 && up(); // let go outside the window
    host.addEventListener("pointerdown", down, true);
    window.addEventListener("pointerup", up, true);
    window.addEventListener("pointercancel", up, true);
    window.addEventListener("pointermove", move, { capture: true, passive: true });

    const offMoves = transport.subscribeToMoves(() => now.again());
    const offRequests = onFollowPlayhead((show) => {
      now.again();
      const x = playhead.current;
      if (show && !transport.get().playing && x >= 0 && !shows(viewOf(s), x)) s.scrollLeft = Math.max(0, x - (s.clientWidth - inset) / 2);
    });
    return () => {
      host.removeEventListener("pointerdown", down, true);
      window.removeEventListener("pointerup", up, true);
      window.removeEventListener("pointercancel", up, true);
      window.removeEventListener("pointermove", move, true);
      offMoves();
      offRequests();
    };
  }, [scroller, inset]);

  const stopped = useCallback((x: number) => {
    playhead.current = x;
    setPlace(null);
  }, []);

  return { follow, stopped, button: place && <FollowButton place={place} /> };
}

/** On the side the playhead went to. In the page's body: the view it belongs to scrolls and clips. */
function FollowButton({ place }: { place: Place }) {
  const key = keysFor("followPlayhead", currentKeyOverrides())[0] ?? "";
  return createPortal(
    <button
      type="button"
      className="follow-button"
      data-side={place.side}
      style={place.side === "left" ? { left: place.x, bottom: window.innerHeight - place.y } : { right: window.innerWidth - place.x, bottom: window.innerHeight - place.y }}
      title={t("You scrolled away, so the view stays here. Follow the playhead again ({key})", { key })}
      onClick={() => followPlayhead()}
    >
      <svg viewBox="0 0 16 16" aria-hidden="true">
        <path d={place.side === "left" ? "M13 8H3M7 4L3 8l4 4" : "M3 8h10M9 4l4 4-4 4"} />
      </svg>
      {t("Follow")}
      {key && <kbd>{key}</kbd>}
    </button>,
    document.body,
  );
}
