// The export report's wording (ui/src/settings/loudness.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { advice, formatLufs, TARGETS } from "../../ui/src/settings/loudness.ts";

test("loudness reads with a real minus sign and one decimal", () => {
  assert.equal(formatLufs(-14.04), "−14.0");
  assert.equal(formatLufs(0.5), "0.5");
  assert.equal(formatLufs(null), "—");
});

test("the report says what streaming services will do with the song", () => {
  assert.match(advice(-9, -0.2)[0], /turn it down by about 5\.0 dB/);
  assert.match(advice(-9, -0.2)[1], /−0\.2 dBTP/);
  assert.match(advice(-20, -3)[0], /about 6\.0 dB quieter/);
  assert.equal(advice(-20, -3).length, 1); // peaks fine: no warning
  assert.match(advice(-14.2, -1.5)[0], /at the loudness/);
  assert.match(advice(null, null)[0], /silent/);
});

test("every normalising target is a real loudness", () => {
  for (const t of TARGETS) assert.ok(t.lufs <= -14 && t.lufs >= -23, t.id);
});
