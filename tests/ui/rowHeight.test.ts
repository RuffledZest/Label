import { test } from "node:test";
import assert from "node:assert/strict";
import { LOWEST_ROW, rowHeights, TALLEST_ROW, zoomedRow } from "../../ui/src/pianoroll/rowHeight.ts";

test("scrolling up makes the rows taller, down lower, within the limits", () => {
  assert.ok(zoomedRow(14, -100) > 14);
  assert.ok(zoomedRow(14, 100) < 14);
  assert.equal(zoomedRow(14, -1e5), TALLEST_ROW);
  assert.equal(zoomedRow(14, 1e5), LOWEST_ROW);
});

test("vocal clips and other notes keep a height each, in whole pixels", () => {
  assert.equal(rowHeights.get(true), 20);
  const taller = rowHeights.zoom(false, -100);
  assert.equal(taller, 16);
  assert.equal(rowHeights.get(false), 16);
  assert.equal(rowHeights.get(true), 20);
  // Small steps of a touchpad add up, though one alone changes no whole pixel.
  assert.equal(rowHeights.zoom(true, -5), 20);
  for (let i = 0; i < 9; i++) rowHeights.zoom(true, -5);
  assert.ok(rowHeights.get(true) > 20);
});
