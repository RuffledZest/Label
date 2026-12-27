/** The view along the song: how far it is scrolled, and how much of the lanes it shows, in pixels. */
export type View = { left: number; width: number };

/** Room kept between the playhead and the view's edges when the view moves along with it. */
const EDGE_PX = 24;

/**
 * Whether one view (the timeline, or an open editor) moves along with the playhead while the song plays.
 * It does until the user scrolls or zooms to a place the playhead isn't: then the view stays there. It
 * follows again when the user scrolls back to the playhead, moves it, starts playing, or asks for it (F).
 * While something in the view is being dragged it stands still, as the thing would move under the pointer.
 * No React or page here, so tests/ui can run it.
 */
export class Following {
  /** The user looks elsewhere: the view stays. */
  away = false;
  private last: number | null = null;
  private held = false;

  /** The playhead is at x, some 30 times a second while playing. Returns where to scroll the view, or null
      to leave it. `end` is where the lanes end: a clip's editor has no place for a playhead outside it. */
  tick(x: number, view: View, end = Infinity): number | null {
    const moved = this.last !== null && Math.abs(view.left - this.last) > 1;
    const there = shows(view, x);
    this.last = view.left;
    if (moved) this.away = !there;
    else if (this.held && !there) this.away = true;
    if (moved || this.held || this.away || x < 0 || x > end) return null;
    return x > view.left + view.width - EDGE_PX || x < view.left ? Math.max(0, x - EDGE_PX) : null;
  }

  /** The view was scrolled here, not by the user. */
  scrolledTo(left: number) {
    this.last = left;
  }

  /** The pointer went down (or up) in the lanes. */
  hold(on: boolean) {
    this.held = on;
  }

  /** Follow again, from wherever the view is. */
  again() {
    this.away = false;
    this.last = null;
  }
}

/** Whether x is in the view. */
export const shows = (view: View, x: number) => x >= view.left && x <= view.left + view.width;

// F, and going to a marker or the start: every open view follows again.
const requests = new EventTarget();
/** `show`: also scroll to the playhead while the song is stopped. */
export function followPlayhead(show = false) {
  requests.dispatchEvent(new CustomEvent<boolean>("follow", { detail: show }));
}
export function onFollowPlayhead(handler: (show: boolean) => void) {
  const listener = (e: Event) => handler((e as CustomEvent<boolean>).detail);
  requests.addEventListener("follow", listener);
  return () => requests.removeEventListener("follow", listener);
}
