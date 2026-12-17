// The ÷2, ×2, ×2/3 and ×3/2 buttons next to a detected tempo (ui/src/arrange/tempoMultiples.ts).
// Run: node --experimental-strip-types --test tests/ui/*.test.ts
import { test } from "node:test";
import assert from "node:assert/strict";
import { stepTempo, TEMPO_MULTIPLES } from "../../ui/src/arrange/tempoMultiples.ts";

const factor = (label: string) => TEMPO_MULTIPLES.find((m) => m.label === label)!.factor;
const near = (a: number | null, b: number) => assert.ok(a !== null && Math.abs(a - b) < 1e-9, `${a} != ${b}`);

test("a beat at 160 BPM heard as 106.67 comes back with ×3/2, exactly", () => {
  near(stepTempo(160 * (2 / 3), factor("×3/2"), 20, 999), 160);
});

test("halving and doubling; steps aren't rounded, so they chain back exactly", () => {
  near(stepTempo(87.5, factor("×2"), 20, 999), 175);
  near(stepTempo(175, factor("÷2"), 20, 999), 87.5);
  const twoThirds = stepTempo(100, factor("×2/3"), 20, 999)!;
  near(twoThirds, 200 / 3);
  near(stepTempo(twoThirds, factor("×3/2"), 20, 999), 100);
});

test("steps chain: ÷2 then ×3/2 is three quarters", () => {
  near(stepTempo(stepTempo(160, factor("÷2"), 20, 999)!, factor("×3/2"), 20, 999), 120);
});

test("a step that leaves the range gives null", () => {
  assert.equal(stepTempo(35, factor("÷2"), 30, 400), null);
  assert.equal(stepTempo(250, factor("×2"), 30, 400), null);
  near(stepTempo(200, factor("×2"), 30, 400), 400);
  near(stepTempo(60, factor("÷2"), 30, 400), 30);
});

test("a step just past the range is off even when it would show inside it", () => {
  // 400.002 shows as 400 and 29.995 as 30, but the engine gets the value itself and refuses it.
  assert.equal(stepTempo(200.001, factor("×2"), 30, 400), null);
  assert.equal(stepTempo(59.99, factor("÷2"), 30, 400), null);
});
