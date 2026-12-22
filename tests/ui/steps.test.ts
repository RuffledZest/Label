import assert from "node:assert/strict";
import { test } from "node:test";
import { cellAt, cellOf, cellStart, changeLoudness, clearSteps, fillSteps, hitsIn, repeatSteps, STEP_SIZES, stepBeats } from "../../ui/src/pianoroll/steps.ts";

const hit = (pitch: number, start: number, velocity = 90) => ({ pitch, start, length: 0.1, velocity });
const size = (name: string, triplet = false) => STEP_SIZES.find((s) => s.name === name && !!s.triplet === triplet)!;

test("a step's length follows the song's beat", () => {
  assert.equal(stepBeats(size("1/16"), 4), 0.25);
  assert.equal(stepBeats(size("1/16"), 8), 0.5); // 6/8: a beat is an eighth
  assert.ok(Math.abs(stepBeats(size("1/8", true), 4) * 3 - 1) < 1e-9);
});

const sixteenths = { step: 0.25, origin: 0 };

test("a hit played a little early or late is in the step it was meant for", () => {
  const notes = [hit(36, 0.97), hit(38, 1.04)];
  assert.deepEqual(hitsIn(notes, 36, 4, sixteenths), [0]);
  assert.deepEqual(hitsIn(notes, 38, 4, sixteenths), [1]);
  assert.deepEqual(hitsIn(notes, 36, 3, sixteenths), []);
});

test("a step's own left edge is in that step, for triplets and clips off the beat too", () => {
  for (const origin of [0, 0.1, 3.7])
    for (const step of [0.25, stepBeats(size("1/8", true), 4)])
      for (let i = 20; i < 68; i++) assert.equal(cellAt(cellStart(i, { step, origin }), { step, origin }), i);
});

test("in a clip that starts off the beat, steps are the song's", () => {
  const g = { step: 1, origin: 0.5 }; // the clip's beat 0 is the song's 0.5
  assert.deepEqual(fillSteps([], 36, 0, 3, g).map((n) => n.start), [0.5, 1.5, 2.5]); // none before the clip
  assert.equal(cellOf(0.5, g), 1);
});

test("filling keeps the hits already there, in either direction, and leaves other drums alone", () => {
  const notes = [hit(42, 0.5, 40), hit(36, 0.25)];
  const filled = fillSteps(notes, 42, 4, 0, sixteenths);
  assert.deepEqual(filled.slice(0, 2), notes);
  assert.deepEqual(filled.filter((n) => n.pitch === 42).map((n) => n.start).sort(), [0, 0.25, 0.5, 0.75, 1]);
  assert.equal(filled.length, 6);
});

test("emptying takes one drum's hits in those steps only", () => {
  const notes = [hit(42, 0), hit(42, 0.26), hit(42, 0.5), hit(36, 0.25)];
  assert.deepEqual(clearSteps(notes, 42, 1, 0, sixteenths), [notes[2], notes[3]]);
});

test("a repeated bar starts at the next bar, though its last step is empty", () => {
  const hats = [0, 0.5, 1, 1.5, 2, 2.5, 3, 3.5].map((b) => hit(42, b));
  const twice = repeatSteps(hats, hats.keys(), sixteenths, 4)!;
  assert.deepEqual(twice.notes.slice(8).map((n) => n.start), [4, 4.5, 5, 5.5, 6, 6.5, 7, 7.5]);
  assert.deepEqual(twice.select, [8, 9, 10, 11, 12, 13, 14, 15]);
});

test("hits within a beat repeat in the next, and never double one that is there", () => {
  const notes = [hit(36, 0), hit(36, 0.75), hit(36, 1.02), hit(38, 1)];
  const more = repeatSteps(notes, [0, 1], sixteenths, 4)!;
  assert.deepEqual(more.notes.slice(4).map((n) => n.start), [1.75]);
  assert.deepEqual(more.select, [2, 4]);
  assert.equal(repeatSteps(notes, [], sixteenths, 4), null);
});

test("loudness changes together and stays within 1 to 127", () => {
  const notes = [hit(36, 0, 120), hit(38, 1, 60), hit(42, 2, 60)];
  assert.deepEqual(changeLoudness(notes, [0, 1], 20).map((n) => n.velocity), [127, 80, 60]);
  assert.deepEqual(changeLoudness(notes, [1], -200).map((n) => n.velocity), [120, 1, 60]);
});
