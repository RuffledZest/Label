// Drawing in a controller lane at its edges: strokes left of the clip's start, drawn right to
// left, off the grid, on a triplet grid, past the lane's range (ui/src/pianoroll/controllers.ts).
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { laneInfo, paint } from "../../ui/src/pianoroll/controllers.ts";

const mod = laneInfo("cc1")!;
const bend = laneInfo("pitchBend")!;

test("a stroke wholly left of the clip's start sets its last value at beat 0", () => {
  assert.deepEqual(paint([], [[-2, 40], [-1, 80]], 1, mod), [[0, 80], [1, 0]]);
});

test("a stroke that starts left of beat 0 is cut there, at the value it has there", () => {
  assert.deepEqual(paint([], [[-1, 0], [1, 100]], 0.5, mod), [[0, 50], [0.5, 75], [1, 100], [1.5, 0]]);
});

test("a stroke drawn right to left gives the same events as left to right", () => {
  const forwards = paint([], [[1, 0], [2, 100]], 0.5, mod);
  assert.deepEqual(paint([], [[2, 100], [1, 0]], 0.5, mod), forwards);
  assert.deepEqual(forwards, [[1, 0], [1.5, 50], [2, 100], [2.5, 0]]);
});

test("grid lines before the stroke's first point take its first value", () => {
  // Starts at 1.3, so the grid line at 1 holds the first value; the line at 2 is on the slope.
  assert.deepEqual(paint([], [[1.3, 20], [2.2, 110]], 1, mod), [[1, 20], [2, 90], [3, 0]]);
});

test("on a triplet grid each line gets its value, and the beats are kept to six places", () => {
  assert.deepEqual(paint([], [[0, 0], [1, 90]], 1 / 3, mod), [[0, 0], [0.333333, 30], [0.666667, 60], [1, 90], [1.333333, 0]]);
});

test("a stroke past the lane's range is held at its ends", () => {
  const events = paint([], [[0, -20000], [1, 20000]], 0.5, bend);
  assert.deepEqual(events[0], [0, -8192]);
  assert.deepEqual(events.at(-1), [1.5, 0]);
  assert.ok(events.some(([b, v]) => b === 0.5 && v === 0), JSON.stringify(events));
  assert.equal(events.filter(([, v]) => v === 8191).length, 1, "the top is written once, then held");
  assert.ok(events.every(([, v]) => v >= bend.min && v <= bend.max), JSON.stringify(events));
});
