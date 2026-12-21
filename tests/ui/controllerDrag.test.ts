// Drawing in a controller lane with a drag straight up or down (ui/src/pianoroll/controllers.ts).
// The lane records one sample per pointer move at the pointer's exact beat, so such a drag gives
// samples that all share one beat. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { laneInfo, paint } from "../../ui/src/pianoroll/controllers.ts";

const mod = laneInfo("cc1")!;

test("a drag straight up or down sets the value where it ends, not where it started", () => {
  // Pressed at beat 1.2 low, dragged up without moving sideways: every sample has the same beat.
  assert.deepEqual(paint([], [[1.2, 10], [1.2, 40], [1.2, 90]], 1, mod), [[1, 90], [2, 0]]);
  // On a grid line too, and back down again: the last value counts.
  assert.deepEqual(paint([[0, 20]], [[2, 100], [2, 30]], 0.5, mod), [[0, 20], [2, 30], [2.5, 20]]);
  // Up first, then sideways: the latest value at the start, then straight on to the end.
  assert.deepEqual(paint([], [[1, 0], [1, 50], [2, 100]], 0.5, mod), [[1, 50], [1.5, 75], [2, 100], [2.5, 0]]);
});
