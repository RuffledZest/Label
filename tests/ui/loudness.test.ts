// The master strip's loudness readout text (ui/src/mixer/loudness.ts).
import { test } from "node:test";
import assert from "node:assert/strict";
import { loudnessText } from "../../ui/src/mixer/loudness.ts";

test("silence shows dashes, readings one decimal", () => {
  assert.deepEqual(loudnessText({ momentary: null, shortTerm: null, integrated: null, truePeak: null }),
    { measured: true, momentary: "–", shortTerm: "–", integrated: "–", truePeak: "–", over: false });
  const t = loudnessText({ momentary: -12.04, shortTerm: -13.96, integrated: -14, truePeak: -3.25 });
  assert.equal(t.integrated, "-14.0");
  assert.equal(t.momentary, "-12.0");
  assert.equal(t.shortTerm, "-14.0");
  assert.equal(t.truePeak, "-3.3");
  assert.equal(t.over, false);
});

test("a true peak over -1 dBTP is flagged", () => {
  assert.equal(loudnessText({ momentary: -8, shortTerm: -9, integrated: -9, truePeak: -0.4 }).over, true);
  assert.equal(loudnessText({ momentary: -8, shortTerm: -9, integrated: -9, truePeak: -1 }).over, false);
});

test("measured unless the engine says it isn't (too many outputs open)", () => {
  assert.equal(loudnessText({ momentary: null, shortTerm: null, integrated: null, truePeak: null }).measured, true);
  assert.equal(loudnessText({ measured: true, momentary: null, shortTerm: null, integrated: null, truePeak: null }).measured, true);
  assert.equal(loudnessText({ measured: false, momentary: null, shortTerm: null, integrated: null, truePeak: null }).measured, false);
});
