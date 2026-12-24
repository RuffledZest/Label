// The edges of the maths that draws clips that repeat (ui/src/arrange/repeats.ts, used by
// Clip.tsx for the joints between passes and the notes in each): passes shorter than a pixel,
// phases a hair from a whole pass, views that end exactly on a pass, and the timeline's zoom
// limits. tests/ui/repeats.test.ts has the ordinary cases. Run: node --test tests/ui
import assert from "node:assert/strict";
import { test } from "node:test";
import { passesIn, phaseIn, repeatedNotes } from "../../ui/src/arrange/repeats.ts";
import { MAX_PX_PER_SECOND, MIN_PX_PER_SECOND } from "../../ui/src/arrange/layout.ts";

const close = (a: number[], b: number[]) =>
  assert.ok(a.length === b.length && a.every((x, i) => Math.abs(x - b[i]) < 1e-9), `${JSON.stringify(a)} != ${JSON.stringify(b)}`);

test("a pass shorter than a pixel is still counted, up to a limit", () => {
  // 0.1 s at the widest zoom (8 px/s) is under a pixel; a ten-minute view of it has 6000 passes.
  const tiny = 0.1;
  assert.ok(tiny * MIN_PX_PER_SECOND < 1);
  const ten = passesIn(tiny, 0, 600);
  assert.equal(ten.length, 6000);
  assert.ok(Math.abs(ten[5999] - 599.9) < 1e-6);
  // An hour of a 0.05 s pass would be 72,000: the list stops at 20,000, from the view's start.
  const hour = passesIn(0.05, 0, 3600);
  assert.equal(hour.length, 20000);
  assert.equal(hour[0], 0);
  assert.ok(Math.abs(hour[19999] - 999.95) < 1e-6);
  // A pass of 0.0001 or less (or none, or not a number) has nothing to draw.
  assert.deepEqual(passesIn(1e-4, 0, 1), []);
  assert.deepEqual(passesIn(-2, 0, 10), []);
  assert.deepEqual(passesIn(Number.NaN, 0, 10), []);
});

test("a phase a hair from a whole pass counts as the pass's start", () => {
  // Within a millionth of a beat (or second) either side of a whole pass: no phase.
  const nearWhole: [number, number][] = [[4, 4 - 1e-7], [4, 4 + 1e-7], [4, -1e-7], [4, 1e-7], [4, -4 - 1e-7], [4, 400000 - 1e-7], [0.5, 3.5 - 1e-7]];
  for (const [length, phase] of nearWhole) assert.equal(phaseIn(length, phase), 0, `${phase} in a pass of ${length}`);
  // Further than that, the phase is kept.
  assert.ok(Math.abs(phaseIn(4, 4 - 1e-5) - (4 - 1e-5)) < 1e-9);
  assert.ok(Math.abs(phaseIn(4, 1e-5) - 1e-5) < 1e-12);
  assert.ok(Math.abs(phaseIn(4, -1e-5) - (4 - 1e-5)) < 1e-9);
});

test("a view that ends exactly where a pass starts doesn't count that pass", () => {
  assert.deepEqual(passesIn(2, 0, 4), [0, 2]);
  // One that starts exactly on a pass, or a rounding error before it, begins with that pass.
  assert.deepEqual(passesIn(2, 4, 6), [4]);
  assert.deepEqual(passesIn(2, 4 - 1e-12, 6), [4]);
  // Lengths that floating point can't hold exactly: 3 × 0.1 is a hair over 0.3.
  close(passesIn(0.1, 0, 0.3), [0, 0.1, 0.2]);
  close(passesIn(0.1, 0.3, 0.4), [0.3]);
  // A view that starts before the clip begins with its first pass; an empty or reversed view
  // keeps the pass it sits in, or none.
  assert.deepEqual(passesIn(2, -3, 3), [0, 2]);
  assert.deepEqual(passesIn(2, 5, 5), [4]);
  assert.deepEqual(passesIn(2, 6, 5), []);
});

test("notes on a pass's edges: one that ends on it stays, one that starts on it doesn't", () => {
  // The part from 1 to 3 repeats.
  const notes = [
    { pitch: 60, start: 1, length: 2 }, // the whole part
    { pitch: 62, start: 3, length: 1 }, // starts where the part ends: never heard
    { pitch: 64, start: 3 - 5e-7, length: 1 }, // inside by less than a millionth: dropped
    { pitch: 65, start: 0, length: 1 }, // ends where the part starts: never heard
  ];
  const heard = repeatedNotes(notes, { start: 1, length: 2 }, 0, 4);
  assert.deepEqual(heard.map((n) => [n.pitch, n.start, n.length]), [[60, 0, 2], [60, 2, 2]]);
  // A view that ends exactly where the second pass starts has only the first.
  assert.deepEqual(repeatedNotes(notes, { start: 1, length: 2 }, 0, 2).map((n) => n.start), [0]);
});

test("at both zoom limits, a full-width view finds the passes it shows", () => {
  const width = 1920;
  // Zoomed all the way in: 1.6 s of a 2 s pass, well into the song, is inside one pass.
  const inSeconds = width / MAX_PX_PER_SECOND;
  assert.deepEqual(passesIn(2, 1000.2, 1000.2 + inSeconds), [1000]);
  assert.deepEqual(passesIn(2, 1001.5, 1001.5 + inSeconds), [1000, 1002]);
  // Zoomed all the way out: 240 s of the same pass is 120 passes, the last starting at 238 s.
  const out = passesIn(2, 0, width / MIN_PX_PER_SECOND);
  assert.equal(out.length, 120);
  assert.equal(out[119], 238);
  // Where Clip.tsx draws each joint: (start - phase) × px per second, one pass apart in pixels.
  const phase = phaseIn(2, 0.5);
  const joints = passesIn(2, phase, phase + width / MIN_PX_PER_SECOND).map((at) => (at - phase) * MIN_PX_PER_SECOND);
  assert.equal(joints[0], -4);
  assert.equal(joints[1] - joints[0], 2 * MIN_PX_PER_SECOND);
});
