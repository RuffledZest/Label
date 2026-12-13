// Nudging the selected clips (arranging step 5): ← / → by a grid step, Alt for a fine 10 ms.
import { snap, stepFrom, type Step } from "./time.ts";

/** Fine nudges (Alt+← / Alt+→), in seconds. */
export const FINE_NUDGE = 0.01;

/** How far a nudge moves the selection whose clips start at `starts`: the earliest one goes to
    the next grid line in that direction (one step on, if it's on one already), and the rest keep
    their distance from it. Nothing goes before the start of the song. */
export function nudgeDelta(starts: number[], direction: -1 | 1, step: Step, fine: boolean): number {
  if (starts.length === 0) return 0;
  const lead = Math.min(...starts);
  let target: number;
  if (fine) target = lead + direction * FINE_NUDGE;
  else {
    const near = snap(lead, step);
    if (Math.abs(near - lead) < 1e-6) target = stepFrom(lead, direction, step);
    else if (direction > 0) target = near > lead ? near : stepFrom(near, 1, step);
    else target = near < lead ? near : stepFrom(near, -1, step);
  }
  return Math.max(target - lead, -lead);
}
