import assert from "node:assert/strict";
import { test } from "node:test";
import { mustRestart, pathFrom } from "../../ui/src/state/playheadMotion.ts";

const xOf = (seconds: number) => seconds * 64;
const motionFrom = (from: number, x = xOf) => ({ from, at: 1000, path: pathFrom(from, x) });
const restarts = (motion: ReturnType<typeof motionFrom>, position: number, now: number, x = xOf) => mustRestart(motion, position, x(position), now);

test("a playhead's path is where the song will be, a quarter second apart", () => {
  const path = pathFrom(2, xOf);
  assert.deepEqual(path.slice(0, 3), [128, 144, 160]);
  assert.equal(path.at(-1), 12 * 64);
});

test("its motion carries on through uneven ticks, and starts again after a seek or a loop's end", () => {
  const motion = motionFrom(2);
  assert.equal(restarts(motion, 3, 2000), false);
  assert.equal(restarts(motion, 3.015, 2000), false);
  assert.equal(restarts(motion, 2.985, 2000), false);
  assert.equal(restarts(motion, 0, 2000), true);
  assert.equal(restarts(motion, 8, 2000), true);
});

test("its motion starts again before it runs out", () => {
  const motion = motionFrom(0);
  assert.equal(restarts(motion, 8.9, 9900), false);
  assert.equal(restarts(motion, 9.1, 10100), true);
});

test("a tempo change bends the path", () => {
  const slower = (seconds: number) => (seconds < 1 ? seconds * 100 : 100 + (seconds - 1) * 50);
  const motion = motionFrom(0, slower);
  assert.equal(motion.path.length, 41);
  for (let t = 0; t < 8; t += 0.03) assert.equal(restarts(motion, t, 1000 + t * 1000, slower), false, `${t}`);
});

test("in a repeating clip the line jumps to the next pass, and never slides there", () => {
  const passes = (seconds: number) => (seconds % 2) * 100; // two seconds long
  for (const from of [0, 0.1, 1.6, 1.9, 1.999, 2]) {
    const { path } = motionFrom(from, passes);
    assert.ok(path.every((x, i) => i === 0 || x >= path[i - 1]), `from ${from}: ${path}`);
  }
  // Followed as the window does, at each tick: never far from where it belongs.
  let motion = motionFrom(0, passes);
  for (let t = 0; t < 7; t += 0.033) {
    const now = 1000 + t * 1000;
    if (restarts(motion, t, now, passes)) motion = { from: t, at: now, path: pathFrom(t, passes) };
    const gone = (now - motion.at) / 250, i = Math.floor(gone);
    const shown = motion.path[i] + ((motion.path[i + 1] ?? motion.path[i]) - motion.path[i]) * (gone - i);
    assert.ok(Math.abs(shown - passes(t)) <= 5.1, `at ${t}: ${shown}, not ${passes(t)}`);
  }
});

test("a line that stands still, or a clip that hasn't begun, is no jump each step", () => {
  assert.equal(pathFrom(0, () => 40).length, 41);
});
