// The song's bars in a clip's note editor (ui/src/pianoroll/bars.ts): a clip that starts partway
// through a bar, and time-signature changes along the song. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { barEndAfter, editorBars } from "../../ui/src/pianoroll/bars.ts";
import type { Grid } from "../../ui/src/arrange/time.ts";

const plain: Grid = { bpm: 120, timeSignature: [4, 4] };
// Two bars of 4, then 3/4 from beat 8 (bar 3), then 5 from beat 14 (bar 5).
const changes: Grid = {
  bpm: 120,
  timeSignature: [4, 4],
  meters: [
    { beat: 0, numerator: 4 },
    { beat: 8, numerator: 3 },
    { beat: 14, numerator: 5 },
  ],
};

test("a clip on bar 1 shows bars of the song's length from its start", () => {
  assert.deepEqual(editorBars(plain, 0, 12), [
    { beat: 0, bar: 1 },
    { beat: 4, bar: 2 },
    { beat: 8, bar: 3 },
    { beat: 12, bar: 4 },
  ]);
});

test("a clip starting on bar 3 is numbered from bar 3", () => {
  assert.deepEqual(editorBars(plain, 8, 8).map((b) => b.bar), [3, 4, 5]);
});

test("a clip starting partway through a bar has its first line at the next bar", () => {
  // Content starts at song beat 6 (halfway through bar 2): bar 3 is two beats in.
  assert.deepEqual(editorBars(plain, 6, 10), [
    { beat: 2, bar: 3 },
    { beat: 6, bar: 4 },
    { beat: 10, bar: 5 },
  ]);
});

test("bars follow time-signature changes", () => {
  assert.deepEqual(editorBars(changes, 0, 24), [
    { beat: 0, bar: 1 },
    { beat: 4, bar: 2 },
    { beat: 8, bar: 3 },
    { beat: 11, bar: 4 },
    { beat: 14, bar: 5 },
    { beat: 19, bar: 6 },
    { beat: 24, bar: 7 },
  ]);
  // The same lines from a clip whose content starts at beat 10 (in bar 3).
  assert.deepEqual(editorBars(changes, 10, 10), [
    { beat: 1, bar: 4 },
    { beat: 4, bar: 5 },
    { beat: 9, bar: 6 },
  ]);
});

test("content starting before the song still shows bar 1 at the song's start", () => {
  assert.deepEqual(editorBars(plain, -2, 6), [
    { beat: 2, bar: 1 },
    { beat: 6, bar: 2 },
  ]);
});

test("a clip grows to the end of the song bar its last note is in", () => {
  assert.equal(barEndAfter(plain, 0, 5), 8);
  assert.equal(barEndAfter(plain, 0, 8), 8, "a note ending on a bar line needs no more");
  assert.equal(barEndAfter(plain, 6, 1), 2, "from mid-bar: to the next song bar line");
  assert.equal(barEndAfter(changes, 0, 9), 11, "inside the 3/4 bar");
  assert.equal(barEndAfter(changes, 0, 15), 19, "inside the 5/4 bar");
  assert.equal(barEndAfter(plain, 0, 8 + 1e-9), 8, "float noise on a bar line");
});

test("a note before the song starts grows its clip to the song's start", () => {
  // Content starts 2 beats before the song: clip beat 1 is song beat -1, so the end is clip beat 2.
  assert.equal(barEndAfter(plain, -2, 1), 2);
  assert.equal(barEndAfter(plain, -2, 2), 2, "the song's start is a bar line");
  assert.equal(barEndAfter(plain, -2, 3), 6, "past it, the next bar line as usual");
});
