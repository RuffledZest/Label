import assert from "node:assert/strict";
import { test } from "node:test";

const { effectDropTarget } = await import("../../ui/src/effects/effectDrop.ts");

const cards = [
  { id: "synth", left: 0, right: 100, instrument: true },
  { id: "eq", left: 100, right: 200 },
  { id: "delay", left: 200, right: 300 },
];

test("an effect lands before the card whose left half the pointer is over", () => {
  assert.deepEqual(effectDropTarget(cards, 120, "delay"), { index: 1, lineX: 100, unchanged: false });
});

test("past the last card it goes to the end", () => {
  assert.deepEqual(effectDropTarget(cards, 900, "eq"), { index: 2, lineX: 300, unchanged: false });
});

test("nothing goes before the instrument", () => {
  assert.equal(effectDropTarget(cards, 5, "delay").index, 1);
});

test("nor before an effect on its notes, which stays before it", () => {
  const withArp = [{ id: "arp", left: -100, right: 0, instrument: true }, ...cards];
  assert.equal(effectDropTarget(withArp, -90, "delay").index, 2);
  assert.equal(effectDropTarget(withArp, 900, "eq").index, 3);
});

test("dropped where it was, nothing changes", () => {
  assert.equal(effectDropTarget(cards, 150, "eq").unchanged, true);
  assert.equal(effectDropTarget(cards, 280, "delay").unchanged, true);
});

test("a track with one effect", () => {
  assert.deepEqual(effectDropTarget([{ id: "eq", left: 10, right: 90 }], 50, "eq"), { index: 0, lineX: 0, unchanged: true });
});
