// Arrange view geometry (ui/src/arrange/layout.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import {
  AUTOMATION_HEIGHT,
  DEFAULT_PX_PER_SECOND,
  HEADER_WIDTH,
  MARKER_LANE_HEIGHT,
  MAX_PX_PER_SECOND,
  METER_LANE_HEIGHT,
  MIN_CLIP_LENGTH,
  MIN_PX_PER_SECOND,
  RULER_HEIGHT,
  TEMPO_HEIGHT,
  TEMPO_LANE_HEIGHT,
  TRACK_HEIGHT,
  trackIndexAt,
  trackRows,
} from "../../ui/src/arrange/layout.ts";

const lanes = (...shown: boolean[]) => ({ automation: { lanes: shown.map((s) => ({ shown: s })) } });

test("the lanes under the ruler add up to TEMPO_HEIGHT", () => {
  assert.equal(TEMPO_HEIGHT, MARKER_LANE_HEIGHT + TEMPO_LANE_HEIGHT + METER_LANE_HEIGHT);
});

test("the default zoom is inside the zoom range", () => {
  assert.ok(MIN_PX_PER_SECOND > 0);
  assert.ok(MIN_PX_PER_SECOND <= DEFAULT_PX_PER_SECOND && DEFAULT_PX_PER_SECOND <= MAX_PX_PER_SECOND);
});

test("a trim can make a clip short, but never zero-length", () => {
  assert.ok(MIN_CLIP_LENGTH > 0 && MIN_CLIP_LENGTH < 0.1);
});

test("arrange.css's fallbacks match the header width and ruler height", () => {
  const css = readFileSync(new URL("../../ui/src/arrange/arrange.css", import.meta.url), "utf8");
  const fallbacks = (name: string) => [...css.matchAll(new RegExp(`var\\(--${name},\\s*(\\d+)px\\)`, "g"))].map((m) => Number(m[1]));
  assert.ok(fallbacks("header-width").length > 0);
  assert.ok(fallbacks("ruler-height").length > 0);
  for (const px of fallbacks("header-width")) assert.equal(px, HEADER_WIDTH);
  for (const px of fallbacks("ruler-height")) assert.equal(px, RULER_HEIGHT);
});

test("tracks without automation stack one track height apart", () => {
  assert.deepEqual(trackRows([{}, {}, {}]), { tops: [0, TRACK_HEIGHT, 2 * TRACK_HEIGHT], total: 3 * TRACK_HEIGHT });
  assert.deepEqual(trackRows([]), { tops: [], total: 0 });
});

test("only shown automation lanes add height under their track", () => {
  const first = TRACK_HEIGHT + 2 * AUTOMATION_HEIGHT;
  const rows = trackRows([lanes(true, false, true), lanes(false), {}]);
  assert.deepEqual(rows.tops, [0, first, first + TRACK_HEIGHT]);
  assert.equal(rows.total, first + 2 * TRACK_HEIGHT);
});

test("a y inside a track's row, lanes included, finds that track", () => {
  const { tops, total } = trackRows([lanes(true), {}, {}]);
  const second = TRACK_HEIGHT + AUTOMATION_HEIGHT;
  assert.equal(trackIndexAt(tops, total, 0), 0);
  assert.equal(trackIndexAt(tops, total, TRACK_HEIGHT + 1), 0); // in the first track's lane
  assert.equal(trackIndexAt(tops, total, second - 1), 0);
  assert.equal(trackIndexAt(tops, total, second), 1);
  assert.equal(trackIndexAt(tops, total, total - 1), 2);
});

test("below the last track gives tracks.length; above the first gives 0", () => {
  const { tops, total } = trackRows([{}, {}]);
  assert.equal(trackIndexAt(tops, total, total), 2);
  assert.equal(trackIndexAt(tops, total, total + 500), 2);
  assert.equal(trackIndexAt(tops, total, -10), 0);
  assert.equal(trackIndexAt([], 0, 0), 0);
});
