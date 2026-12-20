// Summaries of the song's tempo map and meters (ui/src/arrange/time.ts): the length of a beat
// and a bar at the start, the fastest beat, whether tempo or meter ever changes, and the clock
// readout.
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import {
  barSeconds, beatSeconds, formatClock, hasMeterChanges, hasTempoChanges, shortestBeatSeconds, type Grid,
} from "../../ui/src/arrange/time.ts";

const near = (a: number, b: number, what = "") => assert.ok(Math.abs(a - b) < 1e-9, `${what} ${a} != ${b}`);

test("a beat at 120 bpm in 4/4 lasts half a second, a bar two seconds", () => {
  const g: Grid = { bpm: 120, timeSignature: [4, 4] };
  near(beatSeconds(g), 0.5);
  near(barSeconds(g), 2);
});

test("the beat is the time signature's note: an eighth in 6/8 at 120 lasts a quarter second", () => {
  const g: Grid = { bpm: 120, timeSignature: [6, 8] };
  near(beatSeconds(g), 0.25);
  near(barSeconds(g), 1.5);
});

test("beat and bar lengths come from the first tempo, not the grid's bpm, when a map is given", () => {
  const g: Grid = { bpm: 90, timeSignature: [4, 4], tempos: [{ beat: 0, bpm: 60 }, { beat: 4, bpm: 240 }] };
  near(beatSeconds(g), 1);
  near(barSeconds(g), 4);
});

test("a bar's length uses the first meter's beats, not the song's time signature", () => {
  const g: Grid = { bpm: 120, timeSignature: [4, 4], meters: [{ beat: 0, numerator: 3 }, { beat: 3, numerator: 5 }] };
  near(barSeconds(g), 1.5);
});

test("the shortest beat is the fastest tempo's, wherever it is", () => {
  const g: Grid = {
    bpm: 120,
    timeSignature: [4, 4],
    tempos: [{ beat: 0, bpm: 120 }, { beat: 8, bpm: 60 }, { beat: 12, bpm: 240 }, { beat: 20, bpm: 100 }],
  };
  near(shortestBeatSeconds(g), 0.25);
  near(shortestBeatSeconds({ bpm: 150, timeSignature: [4, 4] }), 0.4);
});

test("tempo changes: none with no map, one tempo, or only a later duplicate of beat 0", () => {
  assert.equal(hasTempoChanges({ bpm: 120, timeSignature: [4, 4] }), false);
  assert.equal(hasTempoChanges({ bpm: 120, timeSignature: [4, 4], tempos: [] }), false);
  assert.equal(hasTempoChanges({ bpm: 120, timeSignature: [4, 4], tempos: [{ beat: 0, bpm: 120 }] }), false);
  assert.equal(
    hasTempoChanges({ bpm: 120, timeSignature: [4, 4], tempos: [{ beat: 0, bpm: 120 }, { beat: 0, bpm: 90 }] }),
    false,
  );
  assert.equal(
    hasTempoChanges({ bpm: 120, timeSignature: [4, 4], tempos: [{ beat: 0, bpm: 120 }, { beat: 16, bpm: 90 }] }),
    true,
  );
});

test("tempo changes with a bad tempo or a negative beat are ignored", () => {
  const g: Grid = {
    bpm: 120,
    timeSignature: [4, 4],
    tempos: [{ beat: 0, bpm: 120 }, { beat: 4, bpm: 0 }, { beat: -2, bpm: 90 }, { beat: 8, bpm: Number.NaN }],
  };
  assert.equal(hasTempoChanges(g), false);
  near(shortestBeatSeconds(g), 0.5);
});

test("meter changes: none without a list, or with only the first meter", () => {
  assert.equal(hasMeterChanges({ bpm: 120, timeSignature: [4, 4] }), false);
  assert.equal(hasMeterChanges({ bpm: 120, timeSignature: [4, 4], meters: [] }), false);
  assert.equal(hasMeterChanges({ bpm: 120, timeSignature: [4, 4], meters: [{ beat: 0, numerator: 3 }] }), false);
});

test("a meter change on a later bar line counts", () => {
  const g: Grid = { bpm: 120, timeSignature: [4, 4], meters: [{ beat: 0, numerator: 4 }, { beat: 8, numerator: 7 }] };
  assert.equal(hasMeterChanges(g), true);
});

test("a meter change off a bar line, or less than a bar in, is dropped and doesn't count", () => {
  const off: Grid = { bpm: 120, timeSignature: [4, 4], meters: [{ beat: 0, numerator: 4 }, { beat: 6, numerator: 3 }] };
  const early: Grid = { bpm: 120, timeSignature: [4, 4], meters: [{ beat: 0, numerator: 4 }, { beat: 2, numerator: 3 }] };
  assert.equal(hasMeterChanges(off), false);
  assert.equal(hasMeterChanges(early), false);
});

test("the clock reads minutes and seconds to the millisecond", () => {
  assert.equal(formatClock(0), "0:00.000");
  assert.equal(formatClock(5.25), "0:05.250");
  assert.equal(formatClock(65.25), "1:05.250");
  assert.equal(formatClock(600), "10:00.000");
  assert.equal(formatClock(3723.5), "62:03.500");
});

test("the clock never shows a time before the start", () => {
  assert.equal(formatClock(-3), "0:00.000");
});

test("the clock rounds to the nearest millisecond", () => {
  assert.equal(formatClock(1.0004), "0:01.000");
  assert.equal(formatClock(1.0006), "0:01.001");
});
