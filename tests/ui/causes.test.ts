import assert from "node:assert/strict";
import { test } from "node:test";
import { barLength, changeText, verdict } from "../../ui/src/mixer/causes.ts";
import type { CauseFinding } from "../../ui/src/bridge/protocol.ts";

const finding = (...without: number[]): CauseFinding => ({ id: "mud", db: -20, tracks: without.map((w, i) => ({ trackId: `t${i}`, name: "ABCD"[i], without: w })) });

test("the verdict names one track, two that share it, or none", () => {
  assert.equal(verdict(finding(4.2, 0.6, 0)), "Mostly A.");
  assert.equal(verdict(finding(3, 2.5, 0.1)), "Mostly A and B together.");
  assert.equal(verdict(finding(0.6, 0.5, 0.4)), "No track stands out: it is spread over all of them.");
  assert.equal(verdict(finding(60)), "Almost all of it is A.");
});

test("tracks that cancel each other are named, and silence has no cause", () => {
  assert.match(verdict(finding(0.2, -1.4, -3)), /C cancels part of the others/);
  assert.match(verdict({ ...finding(0, 0), db: -100 }), /no sound/);
  assert.match(verdict(finding()), /no sound/);
});

test("a change reads as what the mix does without the track", () => {
  assert.equal(changeText(4.24), "−4.2 dB");
  assert.equal(changeText(-1.5), "+1.5 dB");
  assert.equal(changeText(0.01), "0 dB");
  assert.equal(changeText(60), "almost all of it");
});

test("bars are against the track that matters most, and small differences don't fill them", () => {
  assert.equal(barLength(4, finding(4, 1)), 1);
  assert.equal(barLength(1, finding(4, 1)), 0.25);
  assert.equal(barLength(0.2, finding(0.2)), 0.2);
});
