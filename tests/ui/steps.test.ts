import assert from "node:assert/strict";
import { test } from "node:test";
import { cellAt, changeLoudness, clearSteps, fillSteps, hitIn, STEP_SIZES, stepBeats } from "../../ui/src/pianoroll/steps.ts";

const hit = (pitch: number, start: number, velocity = 90) => ({ pitch, start, length: 0.1, velocity });
const size = (name: string, triplet = false) => STEP_SIZES.find((s) => s.name === name && !!s.triplet === triplet)!;

test("a step's length follows the song's beat", () => {
  assert.equal(stepBeats(size("1/16"), 4), 0.25);
  assert.equal(stepBeats(size("1/16"), 8), 0.5); // 6/8: a beat is an eighth
  assert.ok(Math.abs(stepBeats(size("1/8", true), 4) * 3 - 1) < 1e-9);
});

test("a hit played a little early or late is in the step it was meant for", () => {
  const notes = [hit(36, 0.97), hit(38, 1.04)];
  assert.equal(hitIn(notes, 36, 4, 0.25), 0);
  assert.equal(hitIn(notes, 38, 4, 0.25), 1);
  assert.equal(hitIn(notes, 36, 3, 0.25), -1);
});

test("a step's own left edge is in that step, for triplets too", () => {
  const step = stepBeats(size("1/8", true), 4);
  for (let i = 0; i < 48; i++) assert.equal(cellAt(i * step, step), i);
});

test("filling keeps the hits already there, in either direction, and leaves other drums alone", () => {
  const notes = [hit(42, 0.5, 40), hit(36, 0.25)];
  const filled = fillSteps(notes, 42, 4, 0, 0.25);
  assert.deepEqual(filled.slice(0, 2), notes);
  assert.deepEqual(filled.filter((n) => n.pitch === 42).map((n) => n.start).sort(), [0, 0.25, 0.5, 0.75, 1]);
  assert.equal(filled.length, 6);
});

test("emptying takes one drum's hits in those steps only", () => {
  const notes = [hit(42, 0), hit(42, 0.26), hit(42, 0.5), hit(36, 0.25)];
  assert.deepEqual(clearSteps(notes, 42, 1, 0, 0.25), [notes[2], notes[3]]);
});

test("loudness changes together and stays within 1 to 127", () => {
  const notes = [hit(36, 0, 120), hit(38, 1, 60), hit(42, 2, 60)];
  assert.deepEqual(changeLoudness(notes, [0, 1], 20).map((n) => n.velocity), [127, 80, 60]);
  assert.deepEqual(changeLoudness(notes, [1], -200).map((n) => n.velocity), [120, 1, 60]);
});
