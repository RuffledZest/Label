import { test } from "node:test";
import assert from "node:assert/strict";
import { fitDrums, LOWEST_ROW, rowHeights, TALLEST_ROW, zoomedRow } from "../../ui/src/pianoroll/rowHeight.ts";

test("scrolling up makes the rows taller, down lower, within the limits", () => {
  assert.ok(zoomedRow(14, -100) > 14);
  assert.ok(zoomedRow(14, 100) < 14);
  assert.equal(zoomedRow(14, -1e5), TALLEST_ROW);
  assert.equal(zoomedRow(14, 1e5), LOWEST_ROW);
});

test("vocal clips and other notes keep a height each, in whole pixels", () => {
  assert.equal(rowHeights.get("vocal"), 20);
  const taller = rowHeights.zoom("notes", -100);
  assert.equal(taller, 16);
  assert.equal(rowHeights.get("notes"), 16);
  assert.equal(rowHeights.get("vocal"), 20);
  // Small steps of a touchpad add up, though one alone changes no whole pixel.
  assert.equal(rowHeights.zoom("vocal", -5), 20);
  for (let i = 0; i < 9; i++) rowHeights.zoom("vocal", -5);
  assert.ok(rowHeights.get("vocal") > 20);
});

test("a drum kit's rows fill the room there is, until their height is chosen", () => {
  assert.equal(fitDrums(320, 16), 20);
  assert.equal(fitDrums(900, 16), 22);
  assert.equal(fitDrums(100, 16), 14);
  const chosen = rowHeights.zoom("drums", -200);
  assert.equal(fitDrums(320, 16), chosen);
});
