// Nudging clips (ui/src/arrange/nudge.ts; arranging step 5). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { FINE_NUDGE, nudgeDelta } from "../../ui/src/arrange/nudge.ts";
import type { Grid } from "../../ui/src/arrange/time.ts";

// 120 bpm: a beat is 0.5 s; a quarter-beat step is 0.125 s.
const grid: Grid = { bpm: 120, timeSignature: [4, 4] };
const quarter = { beats: 1 / 4, grid };
const close = (a: number, b: number) => assert.ok(Math.abs(a - b) < 1e-9, `${a} vs ${b}`);

test("a clip on the grid moves one step either way", () => {
  close(nudgeDelta([1], 1, quarter, false), 0.125);
  close(nudgeDelta([1], -1, quarter, false), -0.125);
});

test("a clip off the grid goes to the next grid line that way", () => {
  close(nudgeDelta([1.05], 1, quarter, false), 0.075); // to 1.125
  close(nudgeDelta([1.05], -1, quarter, false), -0.05); // to 1.0
  close(nudgeDelta([1.1], 1, quarter, false), 0.025); // nearest line is 1.125: that's the next one
  close(nudgeDelta([1.1], -1, quarter, false), -0.1); // nearest line is ahead: one step back from it, 1.0
});

test("a group moves by the earliest clip's nudge; fine nudges are 10 ms; nothing goes before 0", () => {
  close(nudgeDelta([2, 1, 3.3], 1, quarter, false), 0.125);
  close(nudgeDelta([1], 1, quarter, true), FINE_NUDGE);
  close(nudgeDelta([0.005], -1, quarter, true), -0.005);
  close(nudgeDelta([0, 2], -1, quarter, false), 0);
  assert.equal(nudgeDelta([], 1, quarter, false), 0);
});

test("bar steps when zoomed far out", () => {
  const bars = { beats: 4, bars: 1, grid };
  close(nudgeDelta([2], 1, bars, false), 2); // bar 2 (2 s) to bar 3 (4 s)
});
