// When earlier versions of a song were saved, in words (ui/src/history/versionTimes.ts).
import assert from "node:assert/strict";
import { test } from "node:test";
import { byDay } from "../../ui/src/history/versionTimes.ts";

const at = (y: number, m: number, d: number, h: number, min: number) => ({ id: `${y}-${m}-${d} ${h}:${min}`, savedAt: new Date(y, m - 1, d, h, min).toISOString() });
const now = new Date(2026, 0, 2, 0, 30);

test("versions are grouped by the calendar day, not by 24 hours", () => {
  const days = byDay([at(2026, 1, 2, 0, 10), at(2026, 1, 1, 23, 50), at(2026, 1, 1, 9, 5), at(2025, 12, 30, 18, 0)], now, "en-US");
  assert.deepEqual(days.map((d) => d.versions.length), [1, 2, 1]);
  assert.deepEqual(days.map((d) => d.day), ["Today", "Yesterday", "Tuesday, December 30, 2025"]);
  assert.match(days[1].versions[1].time, /^9:05\sAM$/);
});

test("in Japanese too, and nothing for none", () => {
  assert.equal(byDay([at(2026, 1, 2, 0, 10)], now, "ja")[0].day, "今日");
  assert.deepEqual(byDay([], now, "en"), []);
});
