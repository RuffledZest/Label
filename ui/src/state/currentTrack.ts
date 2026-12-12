import type { TrackState } from "../bridge/protocol";

/**
 * The current track: the one the user is on, as in Logic. Clicking a track's header or one of its
 * clips makes it current, and so does adding a track. It's highlighted, and (with the "selected
 * track plays MIDI" setting, on by default) it plays the MIDI keyboards and musical typing and
 * records without being armed. The engine keeps the MIDI side (Session::syncMidiInput).
 */
export function nextCurrentTrack(
  current: string | null,
  tracks: Pick<TrackState, "id" | "clips">[],
  previousIds: string[] | null,
  selection: string[],
  selectionChanged: boolean,
): string | null {
  // A clip clicked (the most recent one is last): its track.
  if (selectionChanged && selection.length) {
    const last = selection[selection.length - 1];
    const owner = tracks.find((t) => t.clips.some((c) => c.id === last));
    if (owner) return owner.id;
  }

  // A track just added (one new, none gone): the user is on it now.
  if (previousIds) {
    const before = new Set(previousIds);
    const added = tracks.filter((t) => !before.has(t.id));
    const gone = previousIds.some((id) => !tracks.some((t) => t.id === id));
    if (added.length === 1 && !gone) return added[0].id;
  }

  // Deleted (or another song opened): no current track.
  return current !== null && tracks.some((t) => t.id === current) ? current : null;
}
