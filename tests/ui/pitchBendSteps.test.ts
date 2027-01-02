// Drawing on the Pitch bend lane reads the stroke finer than the grid, so a drawn bend sounds
// smooth; the other lanes keep one event per grid line (ui/src/pianoroll/controllers.ts).
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { BEND_STEP, drawStep, laneInfo, paint, type ControllerEvent } from "../../ui/src/pianoroll/controllers.ts";

const bend = laneInfo("pitchBend")!;
const mod = laneInfo("cc1")!;
const sustain = laneInfo("cc64")!;
const close = (a: number, b: number) => Math.abs(a - b) < 1e-6;
const gaps = (events: ControllerEvent[]) => events.slice(1).map(([b], i) => b - events[i][0]);

test("a bend's step is the grid (in beats) split into equal parts of at most a 32nd of a beat", () => {
  assert.equal(BEND_STEP, 1 / 32);
  assert.ok(close(drawStep(bend, 1), 1 / 32));
  assert.ok(close(drawStep(bend, 1 / 4), 1 / 32));
  assert.ok(close(drawStep(bend, 1 / 16), 1 / 32));
  assert.ok(close(drawStep(bend, 1 / 32), 1 / 32));
  assert.ok(close(drawStep(bend, 1 / 64), 1 / 64), "a grid finer than the step is kept");
  assert.ok(close(drawStep(bend, 1 / 3), 1 / 33), "a triplet grid: 11 parts of a third");
  assert.ok(close(drawStep(bend, 1 / 6), 1 / 36), "6 parts of a sixth");
});

test("the other lanes step on the grid, as before", () => {
  for (const grid of [1, 1 / 4, 1 / 16, 1 / 3]) {
    assert.equal(drawStep(mod, grid), grid);
    assert.equal(drawStep(sustain, grid), grid);
    assert.equal(drawStep(laneInfo("cc74")!, grid), grid);
  }
  assert.deepEqual(paint([], [[0, 0], [1, 100]], 0.25, mod), [[0, 0], [0.25, 25], [0.5, 50], [0.75, 75], [1, 100], [1.25, 0]]);
});

test("a bend up over one beat on the 1/16 grid (a quarter beat) rises in 32 steps, not 4", () => {
  const events = paint([], [[0, 0], [1, 8191]], 1 / 4, bend);
  const rise = events.slice(0, -1);
  assert.equal(rise.length, 33, JSON.stringify(events));
  assert.deepEqual(rise[0], [0, 0]);
  assert.deepEqual(rise.at(-1), [1, 8191]);
  assert.ok(gaps(rise).every((g) => close(g, 1 / 32)), "evenly a 32nd of a beat apart");
  for (let i = 1; i < rise.length; i++) {
    const jump = rise[i][1] - rise[i - 1][1];
    assert.ok(jump > 0 && jump <= Math.ceil(8191 / 32), `step ${i} jumps ${jump}`);
  }
  assert.deepEqual(events.at(-1), [1.25, 0], "back to the centre at the next grid line");
});

test("every grid line the stroke crosses is still an event's beat", () => {
  const events = paint([], [[0, -8000], [2, 8000]], 1 / 3, bend);
  const beats = events.map(([b]) => b);
  for (const line of [0, 1 / 3, 2 / 3, 1, 4 / 3, 5 / 3, 2]) {
    assert.ok(beats.some((b) => Math.abs(b - line) < 1e-5), `no event at ${line}`);
  }
  assert.ok(gaps(events.slice(0, -1)).every((g) => g <= BEND_STEP + 1e-6), "no gap wider than a 32nd until the way back");
  assert.deepEqual(events.at(-1), [2.333333, 0]);
});

test("a long line writes no event that repeats the one before it", () => {
  // Eight bars of 4/4, a slow rise of 100 units: at most one event per unit it moves.
  const events = paint([], [[0, 0], [32, 100]], 1 / 4, bend);
  for (let i = 1; i < events.length; i++) assert.notEqual(events[i][1], events[i - 1][1], `repeat at ${events[i][0]}`);
  assert.ok(events.length <= 102, `${events.length} events`);
  // A flat bend is one event and the way back, however long.
  assert.deepEqual(paint([], [[0, 2048], [64, 2048]], 1 / 4, bend), [[0, 2048], [64.25, 0]]);
});

test("a long stroke's beats stay on the 32nd-of-a-beat lattice", () => {
  const events = paint([], [[0, -8192], [64, 8191]], 1, bend);
  assert.ok(events.length > 1000);
  for (const [beat] of events) assert.ok(close(beat * 32, Math.round(beat * 32)), `beat ${beat} is off the lattice`);
});

test("a short bend drawn off the grid starts at the grid line before it", () => {
  const events = paint([[0, 0]], [[1.1, 0], [1.4, 8191]], 1 / 4, bend);
  assert.deepEqual(events[0], [0, 0]);
  assert.ok(close(events[1][0], 1.125), JSON.stringify(events));
  assert.ok(events.every(([b]) => b === 0 || (b >= 1 && b <= 1.5)));
  assert.deepEqual(events.at(-1), [1.5, 0]);
});
