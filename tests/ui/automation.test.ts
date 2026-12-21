// Automation lanes (ui/src/automation/curve.ts). Run: node --test tests/ui
// The curve samples are the same as "bent curves play the values the lane draws" in
// tests/unit/AutomationTests.cpp, so a lane draws what Tracktion plays.
import { test } from "node:test";
import assert from "node:assert/strict";
import {
  addPoint, bendSegment, dbToFader, faderToDb, formatValue, movePoint, removeBetween, segmentAt, toFlat, toPoints, valueAt,
} from "../../ui/src/automation/curve.ts";

const near = (a: number, b: number, eps = 1e-5) => assert.ok(Math.abs(a - b) <= eps, `${a} != ${b}`);

test("curves match Tracktion's, straight and bent", () => {
  const cases: [number, number, number, number[]][] = [
    [0, 0.2, 0.9, [0.2, 0.34, 0.55, 0.795, 0.9]],
    [0.25, 0.2, 0.9, [0.2, 0.255794, 0.384752, 0.666732, 0.9]],
    [0.25, 0.9, 0.1, [0.9, 0.836235, 0.688854, 0.366592, 0.1]],
    [-0.4, 0.2, 0.9, [0.2, 0.606543, 0.795547, 0.883659, 0.9]],
    [0.8, 0.2, 0.9, [0.2, 0.2, 0.2, 0.242071, 0.9]],
    [0.8, 0.9, 0.1, [0.9, 0.9, 0.9, 0.851918, 0.1]],
    [-0.9, 0.9, 0.1, [0.9, 0.1, 0.1, 0.1, 0.1]],
  ];
  for (const [curve, from, to, expected] of cases) {
    const points = toPoints([0.5, from, curve, 2.5, to, 0]);
    [0.4, 0.9, 1.5, 2.2, 3].forEach((t, i) => near(valueAt(points, t, -1), expected[i]));
  }
  assert.equal(valueAt([], 1, 0.7), 0.7);
});

test("volume reads in dB on Tracktion's fader law", () => {
  near(faderToDb(1), 6);
  near(faderToDb(dbToFader(0)), 0);
  near(faderToDb(dbToFader(-12.5)), -12.5);
  assert.equal(dbToFader(-100), 0);
  assert.equal(formatValue({ kind: "volume", min: 0, max: 1 }, dbToFader(0)), "0.0 dB");
  assert.equal(formatValue({ kind: "volume", min: 0, max: 1 }, dbToFader(-6)), "−6.0 dB");
  assert.equal(formatValue({ kind: "volume", min: 0, max: 1 }, 0), "−∞ dB");
  assert.equal(formatValue({ kind: "pan", min: -1, max: 1 }, -0.5), "L50");
  assert.equal(formatValue({ kind: "pan", min: -1, max: 1 }, 0.001), "C");
  assert.equal(formatValue({ kind: "param", min: 20, max: 20000 }, 440.4), "440");
});

test("points stay in time order when added or moved", () => {
  let points = toPoints([0, 0.5, 0, 2, 0.5, 0]);
  const added = addPoint(points, { time: 1, value: 0.9, curve: 0 });
  assert.equal(added.index, 1);
  points = added.points;
  assert.deepEqual(toFlat(points), [0, 0.5, 0, 1, 0.9, 0, 2, 0.5, 0]);

  // A dragged point stops at its neighbours.
  assert.deepEqual(toFlat(movePoint(points, 1, 5, 0.1)), [0, 0.5, 0, 2, 0.1, 0, 2, 0.5, 0]);
  assert.deepEqual(toFlat(movePoint(points, 1, -3, 0.1)), [0, 0.5, 0, 0, 0.1, 0, 2, 0.5, 0]);
  assert.deepEqual(toFlat(movePoint(points, 2, 9, 0.2)), [0, 0.5, 0, 1, 0.9, 0, 9, 0.2, 0]);

  assert.equal(segmentAt(points, 1.5), 1);
  assert.equal(segmentAt(points, 3), -1);
  assert.equal(bendSegment(points, 1, 3)[1].curve, 1);
  assert.equal(bendSegment(points, 2, 0.3), points); // the last point has no segment
  assert.deepEqual(toFlat(removeBetween(points, 1.5, 0.5)), [0, 0.5, 0, 2, 0.5, 0]);
});

test("values read with as many decimals as the range needs; pan reads right as R", () => {
  assert.equal(formatValue({ kind: "volume", min: 0, max: 1 }, 1), "+6.0 dB"); // the fader's top
  assert.equal(formatValue({ kind: "pan", min: -1, max: 1 }, 0.25), "R25");
  assert.equal(formatValue({ kind: "param", min: 0, max: 24 }, 3.14159), "3.1");
  assert.equal(formatValue({ kind: "param", min: 0, max: 1 }, 0.5), "0.50");
});

test("a bent segment between two equal values stays flat", () => {
  for (const curve of [0.3, -0.3, 0.8, -0.8]) {
    const points = toPoints([0, 0.6, curve, 2, 0.6, 0]);
    [0.1, 1, 1.9].forEach((t) => near(valueAt(points, t, -1), 0.6));
  }
});
