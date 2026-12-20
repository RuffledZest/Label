// Placing values in an automation lane and editing its points (ui/src/automation/curve.ts):
// the parts and edge cases tests/ui/automation.test.ts doesn't cover. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { addPoint, bendSegment, fromUnit, movePoint, removeBetween, removePoint, segmentAt, toFlat, toPoints, toUnit } from "../../ui/src/automation/curve.ts";

const near = (a: number, b: number, eps = 1e-12) => assert.ok(Math.abs(a - b) <= eps, `${a} != ${b}`);

test("a value's place in the lane: the minimum at the bottom, the maximum at the top", () => {
  const pan = { min: -1, max: 1 };
  near(toUnit(pan, -1), 0);
  near(toUnit(pan, 0), 0.5);
  near(toUnit(pan, 1), 1);
  near(toUnit({ min: 20, max: 20000 }, 10010), 0.5);
});

test("a value outside the range sits outside 0..1, not clamped", () => {
  near(toUnit({ min: 0, max: 10 }, 15), 1.5);
  near(toUnit({ min: 0, max: 10 }, -5), -0.5);
});

test("a lane with no range puts every value at the bottom", () => {
  assert.equal(toUnit({ min: 3, max: 3 }, 3), 0);
  assert.equal(toUnit({ min: 5, max: 1 }, 2), 0);
});

test("a place in the lane back to a value, clamped to the range", () => {
  const lane = { min: -1, max: 1 };
  near(fromUnit(lane, 0), -1);
  near(fromUnit(lane, 0.25), -0.5);
  near(fromUnit(lane, 1), 1);
  near(fromUnit(lane, 1.7), 1);
  near(fromUnit(lane, -0.2), -1);
});

test("toUnit and fromUnit undo each other inside the range", () => {
  const lane = { min: 20, max: 20000 };
  for (const v of [20, 440, 1234.5, 20000]) near(fromUnit(lane, toUnit(lane, v)), v, 1e-9);
});

test("removing a point keeps the others in order", () => {
  const points = toPoints([0, 0.1, 0, 1, 0.5, 0.25, 2, 0.9, 0]);
  assert.deepEqual(toFlat(removePoint(points, 1)), [0, 0.1, 0, 2, 0.9, 0]);
  assert.deepEqual(toFlat(removePoint(points, 0)), [1, 0.5, 0.25, 2, 0.9, 0]);
  assert.deepEqual(toFlat(removePoint(points, 2)), [0, 0.1, 0, 1, 0.5, 0.25]);
});

test("removing a point leaves the list it was given unchanged", () => {
  const points = toPoints([0, 0.1, 0, 1, 0.5, 0]);
  const before = toFlat(points);
  const after = removePoint(points, 0);
  assert.notEqual(after, points);
  assert.deepEqual(toFlat(points), before);
});

test("removing an index that isn't there changes nothing", () => {
  const points = toPoints([0, 0.1, 0, 1, 0.5, 0]);
  assert.deepEqual(toFlat(removePoint(points, 5)), toFlat(points));
  assert.deepEqual(toFlat(removePoint(points, -1)), toFlat(points));
  assert.deepEqual(removePoint([], 0), []);
});

test("a point added at the same time as another goes after it", () => {
  const points = toPoints([0, 0.1, 0, 1, 0.5, 0, 2, 0.9, 0]);
  const { points: next, index } = addPoint(points, { time: 1, value: 0.7, curve: 0 });
  assert.equal(index, 2);
  assert.deepEqual(toFlat(next), [0, 0.1, 0, 1, 0.5, 0, 1, 0.7, 0, 2, 0.9, 0]);
  assert.equal(addPoint([], { time: 3, value: 0.2, curve: 0 }).index, 0);
  assert.equal(addPoint(points, { time: 5, value: 0.2, curve: 0 }).index, 3);
});

test("a moved point keeps its bend, and the first point stops at the song's start", () => {
  const points = toPoints([1, 0.1, 0.3, 2, 0.5, 0]);
  const moved = movePoint(points, 0, -4, 0.6);
  assert.deepEqual(toFlat(moved), [0, 0.6, 0.3, 2, 0.5, 0]);
  assert.deepEqual(toFlat(points), [1, 0.1, 0.3, 2, 0.5, 0]);
});

test("a bend is clamped to -1..1 and the first segment can be bent", () => {
  const points = toPoints([0, 0.1, 0, 1, 0.5, 0, 2, 0.9, 0]);
  assert.equal(bendSegment(points, 0, -7)[0].curve, -1);
  assert.equal(bendSegment(points, 0, 0.25)[0].curve, 0.25);
  assert.equal(bendSegment(points, -1, 0.5), points);
});

test("a time on a point belongs to the segment that starts there, except the last point", () => {
  const points = toPoints([0, 0.1, 0, 1, 0.5, 0, 2, 0.9, 0]);
  assert.equal(segmentAt(points, 0), 0);
  assert.equal(segmentAt(points, 1), 0);
  assert.equal(segmentAt(points, 2), 1);
  assert.equal(segmentAt(points, -0.5), -1);
  assert.equal(segmentAt(toPoints([1, 0.2, 0]), 1), -1);
});

test("removing between two times takes the points on both ends too", () => {
  const points = toPoints([0, 0.1, 0, 1, 0.5, 0, 2, 0.9, 0, 3, 0.4, 0]);
  assert.deepEqual(toFlat(removeBetween(points, 1, 2)), [0, 0.1, 0, 3, 0.4, 0]);
  assert.deepEqual(toFlat(removeBetween(points, 2.5, 2.7)), toFlat(points));
});
