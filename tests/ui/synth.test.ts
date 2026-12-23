import { test } from "node:test";
import assert from "node:assert/strict";
import { dragged, envelopePath, envelopePoints, handles, HEIGHT, WIDTH } from "../../ui/src/synth/envelope.ts";
import { noteHertz, panned, seconds, signedShare } from "../../ui/src/synth/format.ts";

const time = (value: number) => ({ id: "", name: "", value, min: 0.001, max: 60, skew: 0.2, text: "" });
const level = (value: number) => ({ id: "", name: "", value, min: 0, max: 100, text: "" });
const env = (a: number, d: number, s: number, r: number) => ({ attack: time(a), decay: time(d), sustain: level(s), release: time(r) });

test("an envelope is drawn from left to right and always fits", () => {
  for (const e of [env(0.001, 0.001, 0, 0.001), env(60, 60, 100, 60), env(0.01, 0.3, 80, 0.25)]) {
    const p = envelopePoints(e);
    const xs = [p.start, p.peak, p.held, p.let, p.end].map((q) => q.x);
    assert.deepEqual(xs, [...xs].sort((a, b) => a - b));
    assert.ok(xs[4] <= WIDTH + 1e-9);
    assert.ok([p.peak, p.held, p.end].every((q) => q.y >= 0 && q.y <= HEIGHT));
    assert.ok(!envelopePath(e).includes("NaN"));
  }
  assert.ok(envelopePoints(env(0.01, 0.3, 100, 1)).held.y < envelopePoints(env(0.01, 0.3, 20, 1)).held.y);
});

test("dragging a handle sets its stage: back where it was, the same value; past the ends, the limits", () => {
  const e = env(0.01, 0.3, 80, 0.25);
  for (const { stage } of handles(e)) {
    const p = e[stage];
    assert.ok(Math.abs(dragged(p, stage, p.value, 0, 0) - p.value) < 1e-9);
    assert.equal(dragged(p, stage, p.value, 1e4, -1e4), p.max);
    assert.equal(dragged(p, stage, p.value, -1e4, 1e4), p.min);
  }
  // The handle stays under the pointer.
  const value = dragged(e.decay, "decay", 0.3, 12, 0);
  const moved = envelopePoints({ ...e, decay: time(value) }).held.x - envelopePoints(e).held.x;
  assert.ok(Math.abs(moved - 12) < 1e-6);
});

test("the synth's values read as their units", () => {
  assert.equal(noteHertz(69), "440 Hz");
  assert.equal(noteHertz(104), "3.3 kHz");
  assert.equal(seconds(0.004), "4.0 ms");
  assert.equal(seconds(0.35), "350 ms");
  assert.equal(seconds(1.2), "1.20 s");
  assert.equal(panned(0), "C");
  assert.equal(panned(-0.5), "L50");
  assert.equal(signedShare(0.3), "+30%");
  assert.equal(signedShare(0), "0%");
});
