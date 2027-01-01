import assert from "node:assert/strict";
import { test } from "node:test";
import { inkOn } from "../../ui/src/arrange/ink.ts";
import { TRACK_HEIGHTS, trackRows } from "../../ui/src/arrange/layout.ts";
import { isTrackSize, nextTrackSize } from "../../ui/src/arrange/trackHeightSizes.ts";

test("a size taller or lower stops at the ends", () => {
  assert.equal(nextTrackSize("small", 1), "medium");
  assert.equal(nextTrackSize("large", 1), "large");
  assert.equal(nextTrackSize("small", -1), "small");
  assert.ok(isTrackSize("large") && !isTrackSize("") && !isTrackSize(null));
});

test("rows go by the chosen height", () => {
  assert.deepEqual(trackRows([{}, {}], TRACK_HEIGHTS.small), { tops: [0, 34], total: 68 });
});

test("a clip's name reads on its track's full colour, light or dark", () => {
  for (const light of ["#5b8def", "#3ccf7a", "#e8b931", "#ef6b5b", "#ffffff"]) assert.equal(inkOn(light), "#0c0c0e", light);
  for (const dark of ["#1b2a55", "#000000", "#5a1020"]) assert.equal(inkOn(dark), "#ffffff", dark);
});
