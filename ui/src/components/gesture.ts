import type { Gesture } from "../bridge/protocol";

/** One change that is a whole gesture (a double-click for the normal value): it begins and is let go at
    once. With only a "start" the control counts as held, and automation in Touch goes on writing it. */
export function atOnce(change: (gesture: Gesture) => void) {
  change("start");
  change("end");
}
