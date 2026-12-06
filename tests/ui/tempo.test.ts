// The plugin editor's beats <-> seconds (ui/src/vocal/tempo.ts), the same maths as
// engine/vocal/core/TempoMap.h (tests/unit/TempoMapTests.cpp). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { tempoMap } from "../../ui/src/vocal/tempo.ts";

const near = (a: number, b: number) => assert.ok(Math.abs(a - b) < 1e-9, `${a} != ${b}`);

test("one tempo: beats and seconds in proportion", () => {
  const t = tempoMap([0, 120]);
  near(t.secondsAt(4), 2);
  near(t.beatAt(3), 6);
  near(t.secondsAt(-1), -0.5);
});

test("across tempo changes, both ways", () => {
  // 120 bpm for 4 beats (2 s), then 60 bpm (a beat a second), then 240 from beat 8 (6 s).
  const t = tempoMap([0, 120, 4, 60, 8, 240]);
  near(t.secondsAt(4), 2);
  near(t.secondsAt(6), 4);
  near(t.secondsAt(8), 6);
  near(t.secondsAt(12), 7);
  for (const beat of [0, 1.5, 4, 5.25, 8, 11]) near(t.beatAt(t.secondsAt(beat)), beat);
  assert.equal(t.bpmAt(5), 60);
});

test("unsorted, invalid or missing changes", () => {
  near(tempoMap([]).secondsAt(2), 1); // 120 bpm
  const t = tempoMap([4, 60, 0, 120, 6, -5, Number.NaN, 90]);
  near(t.secondsAt(6), 4);
  assert.equal(t.bpmAt(100), 60);
});
