// Flattening drift and note edits in the pitch view at their edges (ui/src/pitch/pitch.ts).
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { driftFix, editsFor } from "../../ui/src/pitch/pitch.ts";

const FRAME = 0.01;
const hzOf = (midi: number) => 440 * 2 ** ((midi - 69) / 12);

test("a stretch sung half on 60, half on 61 has its centre between them", () => {
  // An even count of voiced frames: the centre is the mean of the middle two (60.5), so pitch
  // averaging 60.5 needs no fix. Taking either middle value would move it half a semitone.
  const alternating = Array.from({ length: 100 }, (_, i) => hzOf(i % 2 ? 61 : 60));
  const fix = driftFix([[0, 1, 0, 1]], alternating, FRAME);
  for (let i = 20; i < 80; i++) assert.ok(Math.abs(fix[i]) < 0.02, `frame ${i}: ${fix[i]}`);
});

test("an edit past the end of the pitch curve, or with no length, flattens nothing", () => {
  const steady = Array.from({ length: 100 }, () => hzOf(60));
  assert.ok(driftFix([[3, 4, 0, 1]], steady, FRAME).every((v) => v === 0));
  assert.ok(driftFix([[0.5, 0.5, 0, 1]], steady, FRAME).every((v) => v === 0));
  assert.equal(driftFix([[3, 4, 0, 1]], steady, FRAME).length, 100, "one value per frame still");
});

test("far from any pitch to go on, flattening adds nothing", () => {
  // Two seconds, voiced only from 0.9 to 1.1 s, gliding up. The pitch is averaged over 0.2 s
  // twice over, so it reaches 20 frames either side of the voiced part and no further.
  const islands = Array.from({ length: 200 }, (_, i) => (i >= 90 && i < 110 ? hzOf(60 + (i - 100) * 0.02) : 0));
  const fix = driftFix([[0, 2, 0, 1]], islands, FRAME);
  for (let i = 0; i < 70; i++) assert.equal(fix[i], 0, `frame ${i}`);
  for (let i = 130; i < 200; i++) assert.equal(fix[i], 0, `frame ${i}`);
  assert.ok(Math.abs(fix[95]) > 0.01, `the voiced part is flattened: ${fix[95]}`);
});

test("shifts and drifts shorter than the notes count as unmoved and unflattened past their end", () => {
  const notes = [
    { start: 0, length: 0.5, pitch: 60 },
    { start: 0.5, length: 0.5, pitch: 62 },
    { start: 1, length: 0.5, pitch: 64 },
  ];
  assert.deepEqual(editsFor(notes, [2]), [[0, 0.5, 2]]);
  assert.deepEqual(editsFor(notes, [0, 0, 1], [], [0.5]), [[0, 0.5, 0, 0.5], [1, 1.5, 1]]);
  assert.deepEqual(editsFor(notes, []), []);
});
