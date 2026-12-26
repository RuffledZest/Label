import type { TrackState } from "../bridge/protocol";

/** How loud a track must be (dB) to be named as the one that got too loud: well over any mix. */
export const suspectDb = 12;

/** The track the far too loud sound most likely came from: the loudest, if it is that loud itself.
    Folders and buses only pass on what tracks play. */
export function loudestTrack(tracks: Pick<TrackState, "id" | "name" | "kind">[], levels: Record<string, [number, number]>): string | null {
  let name: string | null = null;
  let most = suspectDb;
  for (const track of tracks) {
    if (track.kind === "folder" || track.kind === "bus") continue;
    const db = Math.max(...(levels[track.id] ?? [-100]));
    if (db >= most) [name, most] = [track.name, db];
  }
  return name;
}
