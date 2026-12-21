// The Vocal Editor's curve editing (ui/src/vocal/curves.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { applyStroke, eraseRange, simplify, Stroke, toFlat, toPoints, valueAt, type Point } from "../../ui/src/vocal/curves.ts";

const near = (a: number, b: number) => assert.ok(Math.abs(a - b) < 1e-6, `${a} != ${b}`);

test("a curve is straight lines between points and 0 outside them", () => {
  const c: Point[] = [[1, 0], [2, 10], [3, -10]];
  near(valueAt(c, 0.5), 0);
  near(valueAt(c, 1.5), 5);
  near(valueAt(c, 2.5), 0);
  near(valueAt(c, 3.5), 0);
});

test("a stroke replaces its range and leaves the rest exactly as it was", () => {
  const c: Point[] = [[0, 10], [4, 10]];
  const out = applyStroke(c, [[1, 50], [2, 50]]);
  near(valueAt(out, 0.5), 10);
  near(valueAt(out, 1.5), 50);
  near(valueAt(out, 3), 10);
  near(valueAt(out, 4.5), 0);
});

test("a stroke on an empty curve is the curve; erasing brings back 0", () => {
  const drawn = applyStroke([], [[1, 20], [2, 30]]);
  assert.deepEqual(drawn, [[1, 20], [2, 30]]);
  const erased = eraseRange(drawn, 0, 5);
  assert.deepEqual(erased, []);
  const half = eraseRange([[0, 10], [4, 10]], 2, 3);
  near(valueAt(half, 1), 10);
  near(valueAt(half, 2.5), 0);
  near(valueAt(half, 3.5), 10);
});

test("simplify drops points that change nothing", () => {
  assert.deepEqual(simplify([[0, 0], [1, 0], [2, 5], [3, 10], [4, 15], [5, 0], [6, 0]]), [[1, 0], [4, 15], [5, 0]]);
});

test("a stroke drawn back and forth keeps the last pass, and fills skipped columns", () => {
  const s = new Stroke();
  s.add(0, 0);
  s.add(10, 10); // a quick move: columns 1..9 filled in
  s.add(5, 100); // back over 6..9: redrawn
  const points = s.points(1);
  near(points[0][1], 0);
  near(valueAt(points, 2), 2);
  near(valueAt(points, 5), 100);
  near(valueAt(points, 10), 10);
});

test("a saved curve's flat list reads as points and back; a lone value at the end is dropped", () => {
  assert.deepEqual(toPoints(undefined), []);
  assert.deepEqual(toPoints([]), []);
  assert.deepEqual(toPoints([1, 20, 2, 30, 3]), [[1, 20], [2, 30]]);
  assert.deepEqual(toFlat([[1, 20], [2, 30]]), [1, 20, 2, 30]);
  assert.deepEqual(toFlat(toPoints([0.5, -10, 4, 15])), [0.5, -10, 4, 15]);
});

test("two points on one beat are a step: the later value holds from that beat", () => {
  const c: Point[] = [[1, 5], [1, 9], [2, 20]];
  near(valueAt(c, 1), 9);
  near(valueAt(c, 1.5), 14.5);
});

test("an empty stroke changes nothing, and erasing works whichever way it is dragged", () => {
  const c: Point[] = [[0, 10], [4, 10]];
  assert.equal(applyStroke(c, []), c);
  const erased = eraseRange(c, 3, 2);
  assert.deepEqual(erased, eraseRange(c, 2, 3));
  near(valueAt(erased, 2.5), 0);
  near(valueAt(erased, 1), 10);
});

test("simplify keeps both points of a step on one beat", () => {
  assert.deepEqual(simplify([[0, 5], [1, 5], [1, 20], [2, 20]]), [[0, 5], [1, 5], [1, 20], [2, 20]]);
});

test("a new stroke is empty; a short stroke keeps every point, even at 0", () => {
  const s = new Stroke();
  assert.equal(s.isEmpty, true);
  assert.deepEqual(s.points(10), []);
  s.add(20, 0);
  assert.equal(s.isEmpty, false);
  s.add(21, 0);
  assert.deepEqual(s.points(10), [[2, 0], [2.1, 0]]);
});
