// Which level a toolbar settles on (ui/src/components/fit.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { firstFit } from "../../ui/src/components/fit.ts";

/** The bar needs widths[level] pixels at each level; returns the level chosen and those tried. */
const settle = (widths: number[], room: number) => {
  const tried: number[] = [];
  const level = firstFit(widths.length - 1, (l) => (tried.push(l), widths[l] <= room));
  return { level, tried };
};

test("a toolbar gives up only as much as it has to", () => {
  const widths = [1400, 1300, 1150, 950];
  assert.deepEqual(settle(widths, 1500), { level: 0, tried: [0] });
  assert.deepEqual(settle(widths, 1400), { level: 0, tried: [0] });
  assert.deepEqual(settle(widths, 1280), { level: 2, tried: [0, 1, 2] });
});

test("with too little room even so, it stays on the last level, tried last", () => {
  assert.deepEqual(settle([1400, 1300, 1150, 950], 600), { level: 3, tried: [0, 1, 2, 3] });
  assert.deepEqual(settle([700], 600), { level: 0, tried: [0] });
});
