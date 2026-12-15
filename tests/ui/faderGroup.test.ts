// Faders that move together in the mixer (ui/src/mixer/faderGroup.ts).
import { test } from "node:test";
import assert from "node:assert/strict";
import { clickName, movingWith } from "../../ui/src/mixer/faderGroup.ts";

test("Ctrl+click adds a strip, and again takes it out", () => {
  let g = clickName([], "a", true);
  g = clickName(g, "b", true);
  assert.deepEqual(g, ["a", "b"]);
  assert.deepEqual(clickName(g, "a", true), ["b"]);
});

test("a plain click clears the selection", () => {
  assert.deepEqual(clickName(["a", "b"], "c", false), []);
  assert.deepEqual(clickName(["a", "b"], "a", false), []);
});

test("a selected fader moves the selection; one that isn't moves alone", () => {
  assert.deepEqual(movingWith(["a", "b", "c"], "b", ["a", "b", "c", "d"]), ["a", "b", "c"]);
  assert.equal(movingWith(["a", "b"], "d", ["a", "b", "d"]), null);
});

test("deleted strips drop out; one strip left moves alone", () => {
  assert.deepEqual(movingWith(["a", "b", "c"], "a", ["a", "c"]), ["a", "c"]);
  assert.equal(movingWith(["a", "b"], "a", ["a"]), null);
});
