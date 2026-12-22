// Bent automation segments (ui/src/automation/curve.ts): how a bend shapes a rise, a fall and a
// flat segment. The values themselves are checked against Tracktion's in tests/ui/automation.test.ts;
// these check the rules every bend follows. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { toPoints, valueAt } from "../../ui/src/automation/curve.ts";

const near = (a: number, b: number, eps = 1e-9) => assert.ok(Math.abs(a - b) <= eps, `${a} != ${b}`);

// Bends on both sides of the single-bend range (-0.5..0.5) and past it, where the bend flattens
// into a hold at the ends.
const BENDS = [-1, -0.9, -0.75, -0.6, -0.5, -0.25, 0.25, 0.5, 0.6, 0.75, 0.9, 1];
// A segment from 0.5 s to 2.5 s, read inside it.
const TIMES = [0.6, 0.9, 1.2, 1.5, 1.8, 2.2, 2.4];
const segment = (from: number, curve: number, to: number) => toPoints([0.5, from, curve, 2.5, to, 0]);

test("a fall is a rise turned upside down, at every bend", () => {
  for (const c of BENDS) {
    const rise = segment(0.1, c, 0.9);
    const fall = segment(0.9, c, 0.1);
    for (const t of TIMES) near(valueAt(rise, t, -1) - 0.1, 0.9 - valueAt(fall, t, -1));
  }
  // Tracktion's own samples for a -0.9 fall (tests/ui/automation.test.ts) drop at once; the rise
  // jumps up as fast.
  const rise = segment(0.2, -0.9, 0.9);
  assert.deepEqual([0.9, 1.5, 2.2].map((t) => valueAt(rise, t, -1)), [0.9, 0.9, 0.9]);
});

test("a bend one way is the other bend turned end to end", () => {
  for (const c of BENDS) {
    const bent = segment(0.1, c, 0.9);
    const other = segment(0.1, -c, 0.9);
    for (const t of TIMES) near(valueAt(bent, t, -1) - 0.1, 0.9 - valueAt(other, 3 - t, -1));
  }
});

test("a bent segment starts and ends on its points, and moves only one way between them", () => {
  for (const c of BENDS) {
    for (const [from, to] of [[0.1, 0.9], [0.9, 0.1]]) {
      const points = segment(from, c, to);
      near(valueAt(points, 0.5, -1), from);
      near(valueAt(points, 2.5, -1), to);
      let last = from;
      for (let t = 0.5; t <= 2.5; t += 0.05) {
        const v = valueAt(points, t, -1);
        assert.ok(Math.min(from, to) - 1e-9 <= v && v <= Math.max(from, to) + 1e-9, `bend ${c}: ${v} outside ${from}..${to}`);
        assert.ok(to > from ? v >= last - 1e-9 : v <= last + 1e-9, `bend ${c}: turned back at ${t}`);
        last = v;
      }
    }
  }
});

test("a flat segment stays flat, however it is bent", () => {
  for (const c of BENDS) {
    const points = segment(0.4, c, 0.4);
    for (const t of TIMES) assert.equal(valueAt(points, t, -1), 0.4);
  }
});
