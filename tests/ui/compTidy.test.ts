// How a take folder's comp is tidied before it's shown or sent (normalise in
// ui/src/takes/comp.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { normalise } from "../../ui/src/takes/comp.ts";

const folder = { start: 0, end: 8 };
const takes = [
  { id: 1, start: 0, end: 8 },
  { id: 2, start: 0, end: 8 },
  { id: 3, start: 2, end: 5 },
];

test("an empty comp is one silent stretch across the folder", () => {
  assert.deepEqual(normalise(folder, takes, []), [{ start: 0, end: 8, take: -1 }]);
});

test("gaps between segments, and before and after them, are filled with silence", () => {
  assert.deepEqual(normalise(folder, takes, [{ start: 2, end: 4, take: 1 }, { start: 5, end: 6, take: 2 }]), [
    { start: 0, end: 2, take: -1 },
    { start: 2, end: 4, take: 1 },
    { start: 4, end: 5, take: -1 },
    { start: 5, end: 6, take: 2 },
    { start: 6, end: 8, take: -1 },
  ]);
});

test("segments are put in time order first", () => {
  assert.deepEqual(normalise(folder, takes, [{ start: 4, end: 8, take: 2 }, { start: 0, end: 4, take: 1 }]), [
    { start: 0, end: 4, take: 1 },
    { start: 4, end: 8, take: 2 },
  ]);
});

test("whatever lies outside the folder is cut off", () => {
  assert.deepEqual(normalise({ start: 2, end: 6 }, takes, [{ start: 0, end: 10, take: 1 }]), [
    { start: 2, end: 6, take: 1 },
  ]);
  assert.deepEqual(normalise(folder, takes, [{ start: 9, end: 12, take: 1 }]), [{ start: 0, end: 8, take: -1 }]);
});

test("a take plays only where it has audio: the rest of its segment is silent", () => {
  // Take 3 has audio from 2 s to 5 s.
  assert.deepEqual(normalise(folder, takes, [{ start: 1, end: 6, take: 3 }]), [
    { start: 0, end: 2, take: -1 },
    { start: 2, end: 5, take: 3 },
    { start: 5, end: 8, take: -1 },
  ]);
});

test("a segment of a take with no audio there, or of a take that's gone, is silent", () => {
  assert.deepEqual(normalise(folder, takes, [{ start: 6, end: 7, take: 3 }]), [{ start: 0, end: 8, take: -1 }]);
  assert.deepEqual(normalise(folder, takes, [{ start: 0, end: 4, take: 9 }, { start: 4, end: 8, take: 1 }]), [
    { start: 0, end: 4, take: -1 },
    { start: 4, end: 8, take: 1 },
  ]);
});

test("neighbouring segments of the same take become one", () => {
  assert.deepEqual(normalise(folder, takes, [{ start: 0, end: 3, take: 1 }, { start: 3, end: 8, take: 1 }]), [
    { start: 0, end: 8, take: 1 },
  ]);
  // Silence next to silence merges too: a take-3 segment outside its audio joins the gap.
  assert.deepEqual(normalise(folder, takes, [{ start: 0, end: 1, take: 3 }, { start: 1, end: 8, take: 2 }]), [
    { start: 0, end: 1, take: -1 },
    { start: 1, end: 8, take: 2 },
  ]);
});

test("where segments overlap, the one that starts first keeps the overlap", () => {
  assert.deepEqual(normalise(folder, takes, [{ start: 3, end: 8, take: 2 }, { start: 0, end: 5, take: 1 }]), [
    { start: 0, end: 5, take: 1 },
    { start: 5, end: 8, take: 2 },
  ]);
});

test("pieces shorter than a microsecond are dropped", () => {
  assert.deepEqual(normalise(folder, takes, [{ start: 0, end: 4, take: 1 }, { start: 4, end: 4 + 1e-7, take: 2 }, { start: 4 + 1e-7, end: 8, take: 1 }]), [
    { start: 0, end: 8, take: 1 },
  ]);
});

test("the comp it was given is left unchanged", () => {
  const comp = [{ start: 4, end: 8, take: 2 }, { start: 0, end: 4, take: 2 }];
  normalise(folder, takes, comp);
  assert.deepEqual(comp, [{ start: 4, end: 8, take: 2 }, { start: 0, end: 4, take: 2 }]);
});
