import assert from "node:assert/strict";
import { test } from "node:test";
import { handlesOf, limitsOf, placed } from "../../ui/src/sampler/region.ts";
import { fromSlider, toSlider } from "../../ui/src/mixer/skew.ts";

const whole = { length: 2, start: 0, end: 0, loop: false, loopStart: 0, loopEnd: 0, oneShot: false };

test("a new sound's handles are at its ends, and so is its loop", () => {
  assert.deepEqual(handlesOf(whole), { start: 0, end: 2, loopStart: 0, loopEnd: 2 });
  assert.deepEqual(handlesOf({ ...whole, start: 0.5, end: 1.5 }), { start: 0.5, end: 1.5, loopStart: 0.5, loopEnd: 1.5 });
});

test("handles don't pass each other", () => {
  assert.equal(placed({ ...whole, end: 1 }, "start", 1.7), 0.995);
  assert.equal(placed({ ...whole, start: 1 }, "end", 0.2), 1.005);
  assert.equal(placed(whole, "end", 9), 2);
  assert.equal(placed(whole, "start", -1), 0);
});

test("the ends stay outside a loop that is on", () => {
  const looped = { ...whole, loop: true, loopStart: 0.5, loopEnd: 1.5 };
  assert.deepEqual(limitsOf(looped, "start"), [0, 0.5]);
  assert.deepEqual(limitsOf(looped, "end"), [1.5, 2]);
  assert.deepEqual(limitsOf({ ...looped, loop: false }, "start"), [0, 1.995]);
  assert.deepEqual(limitsOf({ ...looped, oneShot: true }, "start"), [0, 1.995]); // its loop isn't in use
  assert.equal(placed(looped, "loopStart", 1.9), 1.495);
  // A loop over everything goes along with the part's ends.
  assert.deepEqual(limitsOf({ ...whole, loop: true }, "start"), [0, 1.995]);
});

test("a range that rises slowly at first: the slider's middle is a short time, and it reads back", () => {
  const release = { min: 0, max: 10, skew: 0.274 };
  assert.ok(Math.abs(fromSlider(release, 0.5) - 0.8) < 0.02);
  assert.ok(Math.abs(fromSlider(release, toSlider(release, 0.1)) - 0.1) < 1e-9);
  assert.equal(fromSlider(release, 0), 0);
  assert.equal(fromSlider(release, 1), 10);
  assert.equal(toSlider({ min: -60, max: 12 }, -24), 0.5);
});
