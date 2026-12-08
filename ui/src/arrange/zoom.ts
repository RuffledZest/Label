// Zoom requests from outside the arrange view (the Z shortcut), handled by Arrange, which owns the
// zoom level. A plain event target: no state to share, just "do this now".

export type ZoomRequest = "in" | "out" | "fit";

const requests = new EventTarget();

export function requestZoom(kind: ZoomRequest) {
  requests.dispatchEvent(new CustomEvent<ZoomRequest>("zoom", { detail: kind }));
}

export function onZoomRequest(handler: (kind: ZoomRequest) => void) {
  const listener = (e: Event) => handler((e as CustomEvent<ZoomRequest>).detail);
  requests.addEventListener("zoom", listener);
  return () => requests.removeEventListener("zoom", listener);
}

/** Zoom steps for the buttons: each press doubles or halves the view, like most DAWs. */
export const ZOOM_STEP = 2;

/** Pixels per second that show `seconds` of song in `width` pixels, with a little room after it. */
export function fitZoom(seconds: number, width: number, min: number, max: number) {
  const shown = Math.max(seconds, 4) * 1.04;
  return Math.min(max, Math.max(min, Math.max(1, width) / shown));
}
