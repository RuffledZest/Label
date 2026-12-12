// Audio clips' fade curves and gain display (ui/src/arrange/fades.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { clampGain, fadeGain, formatDb } from "../../ui/src/arrange/fades.ts";

const near = (a: number, b: number) => assert.ok(Math.abs(a - b) < 1e-6, `${a} vs ${b}`);

test("every curve runs from silence to full level", () => {
  for (const curve of ["linear", "convex", "concave", "s"] as const) {
    near(fadeGain(curve, 0), 0);
    near(fadeGain(curve, 1), 1);
  }
});

test("half way along: convex is past half, concave below, linear and S at half", () => {
  near(fadeGain("linear", 0.5), 0.5);
  near(fadeGain("convex", 0.5), Math.SQRT1_2);
  near(fadeGain("concave", 0.5), 1 - Math.SQRT1_2);
  near(fadeGain("s", 0.5), 0.5);
});

test("outside 0..1 is held at the ends", () => {
  near(fadeGain("convex", -1), 0);
  near(fadeGain("concave", 2), 1);
});

test("gain reads with a sign, to a tenth of a dB, and stays in range", () => {
  assert.equal(formatDb(2.54), "+2.5 dB");
  assert.equal(formatDb(0), "0.0 dB");
  assert.equal(formatDb(-0.04), "0.0 dB");
  assert.equal(formatDb(-12), "-12.0 dB");
  assert.equal(clampGain(30), 24);
  assert.equal(clampGain(-100), -60);
  assert.equal(clampGain(1.26), 1.3);
});
