import { test } from "node:test";
import assert from "node:assert/strict";
import { angleAt, arcPath, fillOf, turned } from "../../ui/src/components/rangeFill.ts";

test("a slider fills from its origin to its value, whichever is lower", () => {
  assert.deepEqual(fillOf(25, 0, 100), [0, 0.25]);
  assert.deepEqual(fillOf(-0.5, -1, 1, 0), [0.25, 0.5]);
  assert.deepEqual(fillOf(0.5, -1, 1, 0), [0.5, 0.75]);
  assert.deepEqual(fillOf(9, 0, 1), [0, 1]); // outside its range: full, not past the end
  assert.deepEqual(fillOf(1, 1, 1), [0, 0]); // no range
});

test("a knob points up in the middle and sweeps 270 degrees", () => {
  assert.equal(angleAt(0.5), 0);
  assert.equal(angleAt(0), -135);
  assert.equal(angleAt(1), 135);
  assert.equal(arcPath(0.5, 0.5, 13), "");
  assert.match(arcPath(0, 1, 13), / 0 1 1 /); // the long way round
  assert.match(arcPath(0.5, 0.75, 13), /^M16\.00 3\.00A13 13 0 0 1 /);
});

test("dragging a knob 160 px turns it through its range, five times finer with Shift", () => {
  assert.equal(turned(-1, 80, -1, 1, false), 0);
  assert.equal(turned(0, 80, -1, 1, true), 0.2);
  assert.equal(turned(0.9, 500, -1, 1, false), 1);
  assert.equal(turned(0, -500, -24, 24, false), -24);
});
