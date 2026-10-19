import { useSyncExternalStore } from "react";
import type { AutomationLane, TrackAutomation } from "../bridge/protocol";
import { transport } from "../state/transport";
import { toPoints, valueAt } from "./curve";

/** The lane (open or not) of a parameter that has automation, if it has any. */
export const automatedLane = (track: { automation: TrackAutomation }, key: string | undefined) =>
  key ? track.automation.lanes.find((l) => l.key === key && l.points.length > 0) : undefined;

/**
 * Where an automated control is now: while playing, the engine's value (in the tick); stopped,
 * the curve at the playhead (the same maths the engine plays). Undefined without automation, so
 * the control shows its own value. Re-renders only when the value changes.
 */
export function useAutomatedValue(lane: AutomationLane | undefined): number | undefined {
  return useSyncExternalStore(
    (fn) => transport.subscribe(fn),
    () => {
      if (!lane) return undefined;
      const t = transport.get();
      if (t.playing && t.automation[lane.key] !== undefined) return t.automation[lane.key];
      return valueAt(toPoints(lane.points), t.position, lane.value);
    },
  );
}
