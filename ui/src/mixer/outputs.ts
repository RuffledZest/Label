import type { TrackState } from "../bridge/protocol.ts";

type Routed = Pick<TrackState, "id" | "outputId">;

/** The buses a track or bus can play into: not itself, nor one that plays into it already, straight
    or through others (the engine refuses those too: daw/Outputs). No React here: tests/ui/outputs.test.ts. */
export function busesFor<T extends Routed>(track: Routed, buses: readonly T[]): T[] {
  const reaches = (from: T) => {
    const seen = new Set<string>();
    for (let at: T | undefined = from; at && !seen.has(at.id); at = buses.find((b) => b.id === at?.outputId)) {
      if (at.id === track.id) return true;
      seen.add(at.id);
    }
    return false;
  };
  return buses.filter((b) => !reaches(b));
}
