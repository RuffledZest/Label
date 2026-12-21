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

test("changes at or before beat 0 set the starting tempo; the last of them in beat order wins", () => {
  // -2 at 100 bpm is moved to beat 0; the change at beat 0 (140) comes later in beat order and wins.
  const t = tempoMap([-2, 100, 0, 140, 4, 70]);
  assert.equal(t.bpmAt(-1), 140);
  assert.equal(t.bpmAt(0), 140);
  assert.equal(t.bpmAt(2), 140);
  near(t.secondsAt(4), (4 * 60) / 140);
  assert.equal(t.bpmAt(4), 70);
});

test("seconds before 0 and past the last change keep the nearest tempo", () => {
  const t = tempoMap([0, 120, 4, 60]);
  near(t.beatAt(-1), -2);
  near(t.beatAt(10), 4 + 8);
  near(t.beatAt(7.5), 9.5);
  near(t.secondsAt(t.beatAt(7.5)), 7.5);
});
