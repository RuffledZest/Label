import assert from "node:assert/strict";
import { test } from "node:test";
import { decayAt, decayPosition, nextPad, padRows, panning, viewOf } from "../../ui/src/drums/pads.ts";

const notes = Array.from({ length: 16 }, (_, i) => 36 + i);

test("pads show the lowest note at the bottom left", () => {
  assert.deepEqual(padRows(notes).slice(0, 4), [48, 49, 50, 51]);
  assert.deepEqual(padRows(notes).slice(-4), [36, 37, 38, 39]);
});

test("arrow keys move over the pads as they are shown, and stop at the edges", () => {
  assert.equal(nextPad(0, "ArrowUp", 16), 4);
  assert.equal(nextPad(5, "ArrowDown", 16), 1);
  assert.equal(nextPad(3, "ArrowRight", 16), 3);
  assert.equal(nextPad(4, "ArrowLeft", 16), 4);
  assert.equal(nextPad(14, "ArrowUp", 16), 14);
});

test("the Decay slider's right end is the sound as recorded, and places read back", () => {
  assert.equal(decayAt(1), 0);
  assert.equal(decayPosition(0), 1);
  for (const at of [0, 0.25, 0.5, 0.9]) assert.ok(Math.abs(decayPosition(decayAt(at)) - at) < 1e-9);
  assert.ok(decayAt(decayPosition(10)) > 0); // the longest decay isn't "as recorded"
  assert.ok(decayPosition(0.001) === 0);
});

test("pan reads left, centre, right", () => {
  assert.deepEqual([-1, -0.004, 0.3].map(panning), ["L100", "C", "R30"]);
});

test("a pad's waveform shows its part with room on either side, inside the file", () => {
  assert.deepEqual(viewOf({ start: 1, end: 2, length: 4 }), [0.5, 2.5]);
  assert.deepEqual(viewOf({ start: 0, end: 0, length: 4 }), [0, 4]);
  assert.deepEqual(viewOf({ start: 3, end: 0, length: 4 }), [2.5, 4]);
  assert.deepEqual(viewOf({ start: 1, end: 1.01, length: 4 }), [0.98, 1.03]);
});
