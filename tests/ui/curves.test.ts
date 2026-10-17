// The Vocal Editor's curve editing (ui/src/vocal/curves.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { applyStroke, eraseRange, simplify, Stroke, valueAt, type Point } from "../../ui/src/vocal/curves.ts";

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
