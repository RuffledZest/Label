// Take-folder comps as the Takes editor previews them (ui/src/takes/comp.ts). Run: node --test tests/ui
// The same cases as "swiping across a take..." in tests/unit/TakesTests.cpp, so the preview
// matches what the engine plays.
import { test } from "node:test";
import assert from "node:assert/strict";
import { segmentAt, swipe } from "../../ui/src/takes/comp.ts";

const folder = { start: 0, end: 8 };
const takes = [
  { id: 1, start: 0, end: 8 },
  { id: 2, start: 0, end: 8 },
  { id: 3, start: 2, end: 5 },
];
const show = (comp: { start: number; end: number; take: number }[]) =>
  comp.map((s) => `${s.take}@${s.start.toFixed(2)}-${s.end.toFixed(2)}`).join(" ");

test("a swipe makes its take play there, only where the take has audio", () => {
  let comp = [{ start: 0, end: 8, take: 1 }];
  comp = swipe(folder, takes, comp, 2, 1, 3);
  assert.equal(show(comp), "1@0.00-1.00 2@1.00-3.00 1@3.00-8.00");

  comp = swipe(folder, takes, comp, 3, 0, 8);
  assert.equal(show(comp), "1@0.00-1.00 2@1.00-2.00 3@2.00-5.00 1@5.00-8.00");

  comp = swipe(folder, takes, comp, 1, 1, 2);
  assert.equal(show(comp), "1@0.00-2.00 3@2.00-5.00 1@5.00-8.00");

  assert.equal(show(swipe(folder, takes, comp, 9, 0, 8)), show(comp));
});

test("a swipe backwards works the same, and the segment under a time is found", () => {
  const comp = swipe(folder, takes, [{ start: 0, end: 8, take: 1 }], 2, 3, 1);
  assert.equal(show(comp), "1@0.00-8.00", "from after to: nothing to swipe (the editor orders them)");
  const ordered = swipe(folder, takes, [{ start: 0, end: 8, take: 1 }], 2, 1, 3);
  assert.equal(segmentAt(ordered, 2)?.take, 2);
  assert.equal(segmentAt(ordered, 8), undefined);
});
