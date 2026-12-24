// The song's timeline maths on its tempo map (ui/src/arrange/time.ts): Vocal Pro step 6.
// Beats are the time signature's note, tempos quarter notes per minute (Tracktion's
// lengthOfOneBeatDependsOnTimeSignature). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import {
  beatAt, bpmAtTime, clipBeats, formatBars, gridLines, gridMask, secondsAt, snap, snapStep, stepFrom, tempoSegments,
  type Grid,
} from "../../ui/src/arrange/time.ts";

const near = (a: number, b: number, what = "") => assert.ok(Math.abs(a - b) < 1e-9, `${what} ${a} != ${b}`);

// 120 bpm for two bars of 4/4 (8 beats, 4 s), then 60 bpm (a beat a second) for a bar, then 240.
const changes: Grid = {
  bpm: 120,
  timeSignature: [4, 4],
  tempos: [
    { beat: 0, bpm: 120, time: 0 },
    { beat: 8, bpm: 60, time: 4 },
    { beat: 12, bpm: 240, time: 8 },
  ],
};

test("one tempo, no map: as before (beats in proportion)", () => {
  const g: Grid = { bpm: 120, timeSignature: [4, 4] };
  near(secondsAt(g, 4), 2);
  near(beatAt(g, 3), 6);
  assert.equal(formatBars(2, g), "2.1.1");
  assert.equal(tempoSegments(g).length, 1);
});

test("the beat is the time signature's note", () => {
  // 6/8 at 120 quarter notes a minute: an eighth lasts 0.25 s, a bar 1.5 s.
  const g: Grid = { bpm: 120, timeSignature: [6, 8], tempos: [{ beat: 0, bpm: 120, time: 0 }] };
  near(secondsAt(g, 6), 1.5);
  assert.equal(formatBars(1.5, g), "2.1.1");
});

test("across tempo changes, both ways, matching the engine's times", () => {
  for (const c of changes.tempos!) near(secondsAt(changes, c.beat), c.time!, `beat ${c.beat}`);
  near(secondsAt(changes, 10), 6);
  near(secondsAt(changes, 14), 8.5);
  for (const t of [0, 1.3, 4, 5.5, 8, 9.25]) near(secondsAt(changes, beatAt(changes, t)), t, `round trip ${t}`);
  assert.equal(bpmAtTime(changes, 3.99), 120);
  assert.equal(bpmAtTime(changes, 4), 60);
  assert.equal(bpmAtTime(changes, 100), 240);
});

test("bars and beats read on the map", () => {
  assert.equal(formatBars(4, changes), "3.1.1");
  assert.equal(formatBars(5, changes), "3.2.1");
  assert.equal(formatBars(8.25, changes), "4.2.1");
});

test("snapping lands on the map's beats, and steps by bars across changes", () => {
  // Zoomed so a beat at the fastest tempo (240: 0.25 s) is 25 px: the step is one beat.
  const step = snapStep(changes, 100);
  assert.equal(step.beats, 1);
  near(snap(4.4, step), 4); // the 60 bpm bar: beats a second apart
  near(snap(4.6, step), 5);
  near(snap(8.1, step), 8);
  near(snap(8.2, step), 8.25); // the 240 bpm bar: a quarter second apart
  const bar = { beats: 4, grid: changes };
  near(stepFrom(0, 2, bar), 4);
  near(stepFrom(4, 1, bar), 8);
  near(stepFrom(8, -1, bar), 4);
  near(stepFrom(0, -1, bar), 0); // never before the start
});

test("zoomed out, the step grows at the fastest tempo", () => {
  // A beat at 240 bpm is 0.25 s: at 10 px a second it is 2.5 px, a bar 10 px: two bars.
  assert.equal(snapStep(changes, 10).beats, 8);
});

test("a clip's notes: beats from its content start, on the map", () => {
  // A clip starting at beat 6 (3 s), trimmed by a beat (0.5 s): its content starts at beat 5.
  const c = clipBeats(changes, { start: 3, offset: 0.5 });
  near(c.startBeat, 1);
  near(c.toSeconds(1), 0); // the clip's start
  near(c.toSeconds(3), 1); // beat 8 = 4 s
  near(c.toSeconds(5), 3); // beat 10 = 6 s, at 60 bpm
  near(c.toBeat(3), 5);
});

test("grid lines: every bar and beat at its time", () => {
  const bars = gridLines(changes, 0, 9, 4);
  assert.deepEqual(bars.map((l) => l.time), [0, 2, 4, 8, 9]); // bar 5 (beat 16) is a second after bar 4 at 240
  assert.ok(bars.every((l) => l.bar));
  const beats = gridLines(changes, 3.9, 5.1);
  assert.deepEqual(beats.map((l) => l.beat), [8, 9]);
  assert.deepEqual(beats.map((l) => l.bar), [true, false]);
});

test("the lane mask: a bar and a beat layer per tempo, each clipped to its stretch", () => {
  const m = gridMask(changes, 10, 200);
  assert.equal(m.image.split("repeating-linear-gradient").length - 1, 6);
  // Stretches start at 0, 40 and 80 px; the last runs to the lanes' width.
  assert.equal(m.position, "0px 0, 0px 0, 40px 0, 40px 0, 80px 0, 80px 0");
  assert.equal(m.size, "40px 100%, 40px 100%, 40px 100%, 40px 100%, 120px 100%, 120px 100%");
  // One tempo: one pair over the whole width.
  const one = gridMask({ bpm: 120, timeSignature: [4, 4] }, 10, 200);
  assert.equal(one.size, "200px 100%, 200px 100%");
});

test("a change off the bar keeps bar lines on the bars", () => {
  // A change at beat 6 (mid-bar): the next bar line is 2 beats in, at the new tempo.
  const g: Grid = { bpm: 120, timeSignature: [4, 4], tempos: [{ beat: 0, bpm: 120 }, { beat: 6, bpm: 60 }] };
  const m = gridMask(g, 100, 2000);
  // Second segment: a beat is 100 px, bars 400 px, phase 200 px: stops start at 200 - 400.
  assert.ok(m.image.includes("rgb(0 0 0 / 1) -200px"), m.image);
  near(secondsAt(g, 8), 5);
});

// ---- Time-signature changes (arranging step 2) -------------------------------------------------
import { barAt, barLines, beatOfBar, gridLines as lines2, meterSegments, snap as snap2, stepFrom as stepFrom2, type Grid as G2 } from "../../ui/src/arrange/time.ts";

// 4/4, then 3/4 from bar 3 (beat 8), then 5/4 from bar 6 (beat 17); 120 bpm (half a second a beat).
const meters: G2 = {
  bpm: 120,
  timeSignature: [4, 4],
  meters: [{ beat: 0, numerator: 4 }, { beat: 8, numerator: 3 }, { beat: 17, numerator: 5 }],
};

test("meters: bar numbers along the song", () => {
  assert.deepEqual(meterSegments(meters).map((m) => [m.bar, m.numerator]), [[1, 4], [3, 3], [6, 5]]);
  assert.deepEqual(barAt(meters, 0), { bar: 1, beatInBar: 0, numerator: 4 });
  assert.equal(barAt(meters, 9).bar, 3);
  assert.equal(barAt(meters, 11).bar, 4);
  assert.equal(barAt(meters, 11).beatInBar, 0);
  assert.equal(barAt(meters, 21.5).bar, 6);
  assert.equal(barAt(meters, 22).bar, 7);
  assert.equal(beatOfBar(meters, 4), 11);
  assert.equal(beatOfBar(meters, 7), 22);
  assert.equal(formatBars(5.5, meters), "4.1.1"); // beat 11
});

test("meters: a change off a bar line is ignored, as the engine drops it", () => {
  const bad: G2 = { ...meters, meters: [{ beat: 0, numerator: 4 }, { beat: 6, numerator: 3 }] };
  assert.equal(meterSegments(bad).length, 1);
});

test("meters: grid lines mark each bar's start; ruler marks count bars", () => {
  const bars = lines2(meters, 0, 11).filter((l) => l.bar).map((l) => l.beat);
  assert.deepEqual(bars, [0, 4, 8, 11, 14, 17, 22]);
  assert.deepEqual(barLines(meters, 0, 11).map((l) => l.bar), [1, 2, 3, 4, 5, 6, 7]);
  assert.deepEqual(barLines(meters, 0, 11, 2).map((l) => l.bar), [1, 3, 5, 7]);
});

test("meters: snapping and stepping by bars land on the uneven bar lines", () => {
  const step = { beats: 4, grid: meters, bars: 1 };
  assert.equal(snap2(4.4, step), 4.0); // beat 8.8 -> bar 3 at beat 8
  assert.equal(snap2(4.9, step), 5.5); // beat 9.8 -> bar 4 at beat 11
  assert.equal(stepFrom2(4.0, 1, step), 5.5); // bar 3 -> bar 4
  assert.equal(stepFrom2(8.5, 1, step), 11); // bar 6 (beat 17) -> bar 7 (beat 22)
  assert.equal(stepFrom2(5.5, -1, step), 4.0);
});

import { parseSignature } from "../../ui/src/arrange/time.ts";

test("a typed time signature: beats alone, or beats/beat note", () => {
  assert.deepEqual(parseSignature("3"), { numerator: 3, denominator: undefined });
  assert.deepEqual(parseSignature(" 7 / 8 "), { numerator: 7, denominator: 8 });
  assert.equal(parseSignature("0"), null);
  assert.equal(parseSignature("17"), null);
  assert.equal(parseSignature("3/5"), null);
  assert.equal(parseSignature("three"), null);
});

import { formatClock } from "../../ui/src/arrange/time.ts";

test("the clock rolls over to the next minute instead of showing 60 seconds", () => {
  assert.equal(formatClock(59.9996), "1:00.000");
  assert.equal(formatClock(119.9999), "2:00.000");
  assert.equal(formatClock(59.9994), "0:59.999");
  assert.equal(formatClock(65.25), "1:05.250");
});

test("meters: before the first listed change, bars use the song's own time signature", () => {
  const late: G2 = { bpm: 120, timeSignature: [3, 4], meters: [{ beat: 6, numerator: 4 }, { beat: 14, numerator: 2 }] };
  assert.deepEqual(meterSegments(late).map((m) => [m.beat, m.bar, m.numerator]), [[0, 1, 3], [6, 3, 4], [14, 5, 2]]);
  assert.equal(barAt(late, 5).bar, 2);
});

test("a numerator of 0 counts as 4; tempo changes that are all invalid leave the song's tempo", () => {
  const g: G2 = { bpm: 90, timeSignature: [0, 4] };
  assert.deepEqual(meterSegments(g), [{ beat: 0, bar: 1, numerator: 4 }]);
  assert.equal(barAt(g, 4).bar, 2);
  const broken: G2 = { bpm: 90, timeSignature: [4, 4], tempos: [{ beat: Number.NaN, bpm: 120 }, { beat: 4, bpm: 0 }, { beat: -1, bpm: 60 }] };
  assert.deepEqual(tempoSegments(broken).map((s) => [s.beat, s.bpm]), [[0, 90]]);
  near(secondsAt(broken, 3), 2);
});

// ---- Gliding tempos ------------------------------------------------------------------------------
import { averageBeatSeconds, tempoPoints } from "../../ui/src/arrange/time.ts";

test("a tempo that glides: its steps are timed, its change is still one", () => {
  // 120 to 60 over two beats, in the engine's steps of a quarter beat.
  const steps = Array.from({ length: 7 }, (_, i) => ({ beat: (i + 1) / 4, bpm: 120 - (i + 1) * 7.5 }));
  const g: Grid = { bpm: 120, timeSignature: [4, 4], tempos: [{ beat: 0, bpm: 120, ramp: true, steps }, { beat: 2, bpm: 60 }, { beat: 6, bpm: 90, ramp: true }] };
  assert.equal(tempoSegments(g).length, 10);
  const points = tempoPoints(g);
  assert.deepEqual(points.map((p) => [p.beat, p.bpm, p.change, p.ramp]), [[0, 120, 0, true], [2, 60, 1, false], [6, 90, 2, false]]); // nothing after the last
  const sum = [120, ...steps.map((s) => s.bpm)].reduce((t, bpm) => t + 15 / bpm, 0);
  near(points[1].time, sum);
  near(beatAt(g, secondsAt(g, 1.3)), 1.3);
  assert.equal(bpmAtTime(g, secondsAt(g, 1) + 1e-6), 90);
  // The average length of a beat on the way, however long the glide: 2 s of beats at 120 to 60.
  near(averageBeatSeconds(points[0], 60), Math.log(2));
  near(averageBeatSeconds(points[0], 120), 0.5);
});

test("a glide's lane mask has a layer per beat and bar, not per step", () => {
  const steps = Array.from({ length: 31 }, (_, i) => ({ beat: (i + 1) / 4, bpm: 120 - (i + 1) }));
  const g: Grid = { bpm: 120, timeSignature: [4, 4], tempos: [{ beat: 0, bpm: 120, ramp: true, steps }, { beat: 8, bpm: 88 }] };
  assert.equal(gridMask(g, 50, 1000).image.split("repeating-linear-gradient").length - 1, 8 + 2 + 2);
});
