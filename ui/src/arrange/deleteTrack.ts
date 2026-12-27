import { send } from "../bridge/client";
import type { TrackState } from "../bridge/protocol";

/** What the Delete key acts on: the track whose header was pressed (or whose name got the keyboard) last,
    until something else is. Clips stay selected when a header is pressed, so they can't say. */
let pressed: string | null = null;
export const pressedTrack = () => pressed;
/** Clips were selected meanwhile (Ctrl+A, say): the key is about them again. */
export const forgetPressedTrack = () => void (pressed = null);

const HEADER = ".track-header";
/** The header's own controls: pressing Mute isn't choosing the track to delete. */
const CONTROLS = "input, select, .track-controls, .track-delete, .track-input, .track-voice";

/** Watches presses in the window. Returns the function that stops it. */
export function watchPressedTrack(window: Window) {
  const press = (e: Event) => {
    const target = e.target as Element;
    if (!target.closest || target.closest("dialog, [role=menu]")) return; // about what was pressed before
    const header = target.closest(CONTROLS) ? null : target.closest(HEADER);
    pressed = header?.closest<HTMLElement>("[data-track]")?.dataset.track ?? null;
  };
  const focus = (e: Event) => {
    if ((e.target as Element).closest?.(".track-name")) press(e);
  };
  window.addEventListener("pointerdown", press, true);
  window.addEventListener("focusin", focus, true);
  return () => {
    window.removeEventListener("pointerdown", press, true);
    window.removeEventListener("focusin", focus, true);
    pressed = null;
  };
}

// Which track is asked about: the header's button and menu, the key and the command finder ask, and the
// window draws the question (DeleteTrackDialog).
let asked: string | null = null;
const listeners = new Set<() => void>();
export function askToDelete(trackId: string | null) {
  asked = trackId;
  listeners.forEach((l) => l());
}
export const deleteAsked = {
  subscribe(listener: () => void) {
    listeners.add(listener);
    return () => void listeners.delete(listener);
  },
  current: () => asked,
};

/** Deletes a track, asking first if there is something on it. An empty one goes at once (Undo brings
    either back). */
export async function deleteTrack(track: Pick<TrackState, "id" | "kind" | "clips">, onNotice: (message: string) => void) {
  if (track.kind === "folder" || track.kind === "bus" || track.clips.length) return askToDelete(track.id);
  const reply = await send({ type: "track.delete", id: track.id });
  if (!reply.ok) onNotice(reply.error);
}
