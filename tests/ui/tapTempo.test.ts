import assert from "node:assert/strict";
import { test } from "node:test";
import { addTap, tapsPerMinute } from "../../ui/src/state/tapTempo.ts";
import { recentEntries, recentPlaces } from "../../ui/src/state/recentSongs.ts";

const tapAll = (times: number[]) => times.reduce<number[]>(addTap, []);

test("even taps give their tempo, uneven ones their average", () => {
  assert.equal(tapsPerMinute(tapAll([0])), null);
  assert.equal(tapsPerMinute(tapAll([0, 500, 1000, 1500])), 120);
  assert.equal(Math.round(tapsPerMinute(tapAll([0, 520, 990, 1510, 2000]))!), 120);
});

test("a pause, a missed beat or another tempo starts again", () => {
  assert.deepEqual(tapAll([0, 500, 1000, 4000]), [4000]);
  assert.deepEqual(tapAll([0, 500, 1000, 2000]), [2000]);
  assert.deepEqual(tapAll([0, 1000, 2000, 2400]), [2400]);
});

test("a long run follows the last taps", () => {
  const drift = Array.from({ length: 40 }, (_, i) => i * 500);
  assert.equal(tapAll(drift).length, 16);
  assert.equal(tapsPerMinute(tapAll(drift)), 120);
});

test("recent songs: the open one is left out, same names say their folder", () => {
  const paths = ["C:\\Songs\\Dawn.label", "C:\\Songs\\Open.label", "D:\\Old\\Dawn.label", "/home/a/Rain.label"];
  assert.deepEqual(recentEntries(paths, "C:\\Songs\\Open.label").map((e) => e.label), ["Dawn (Songs)", "Dawn (Old)", "Rain"]);
  assert.equal(recentEntries(paths, null, 2).length, 2);
  assert.deepEqual(recentPlaces(paths, 1), [{ path: paths[0], name: "Dawn", folder: "Songs" }]);
});
