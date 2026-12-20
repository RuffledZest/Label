// An audio clip's pitch view (ui/src/pitch/pitch.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { curveRuns, fittingZoom, midiOf, noteBars, pitchName, pitchRange, xOfSource, ZOOMS } from "../../ui/src/pitch/pitch.ts";

const close = (a: number, b: number, tolerance = 1e-9) => assert.ok(Math.abs(a - b) <= tolerance, `${a} vs ${b}`);
const plain = { warp: [], sourceLength: 4, offset: 0, speed: 1, pitch: 0 };

test("pitches are named by the nearest note and how far off it they are", () => {
  close(midiOf(440), 69);
  close(midiOf(220), 57);
  close(midiOf(261.6255653), 60, 1e-6);
  assert.equal(pitchName(69), "A4");
  assert.equal(pitchName(60), "C4");
  assert.equal(pitchName(61.12), "C♯4 +12¢");
  assert.equal(pitchName(56.92), "A3 −8¢");
  assert.equal(pitchName(23.5), "C1 −50¢"); // halfway rounds up
  assert.equal(pitchName(11), "B-1");
});

test("the file's moments go where the clip plays them: trimmed, faster, warped", () => {
  close(xOfSource(plain, 1, 100), 100);
  // Its first 0.5 s trimmed off, at double speed: the file's 2 s plays 0.75 s in.
  close(xOfSource({ ...plain, offset: 0.5, speed: 2 }, 2, 100), 50);
  // The file's 1 s pinned to 1.5 s.
  close(xOfSource({ ...plain, warp: [{ source: 1, at: 1.5 }] }, 1, 100), 150);
});

test("notes become bars at the pitch they sound, cut at the clip's visible edges", () => {
  const notes = [
    { start: 0, length: 0.5, pitch: 57 },
    { start: 0.5, length: 1, pitch: 60.1 },
    { start: 3, length: 0.5, pitch: 64 },
  ];
  const bars = noteBars({ ...plain, pitch: 2 }, notes, 100, 200);
  assert.deepEqual(
    bars.map((b) => [b.x, b.width, Math.round(b.pitch * 100) / 100]),
    [[0, 50, 59], [50, 100, 62.1]],
  );
  // Trimmed by 0.25 s: the first note starts before the clip and is cut at 0.
  const trimmed = noteBars({ ...plain, offset: 0.25 }, notes, 100, 400);
  assert.deepEqual(trimmed.map((b) => [b.x, b.width]), [[0, 25], [25, 100], [275, 50]]);
});

test("the curve breaks where the sound isn't voiced and outside the clip", () => {
  // Every 0.1 s: voiced, voiced, silent, voiced, voiced, voiced (the last past a 45 px clip).
  const found = { framePeriod: 0.1, hz: [220, 220, 0, 440, 440, 440] };
  const runs = curveRuns(plain, found, 100, 45);
  assert.equal(runs.length, 2);
  assert.deepEqual(runs[0].map((p) => [p.x, p.pitch]), [[0, 57], [10, 57]]);
  assert.deepEqual(runs[1].map((p) => [Math.round(p.x), p.pitch]), [[30, 69], [40, 69]]);
  // A lone voiced frame is no line.
  assert.deepEqual(curveRuns(plain, { framePeriod: 0.1, hz: [0, 220, 0] }, 100, 100), []);
  // The clip's pitch change moves the curve.
  assert.equal(curveRuns({ ...plain, pitch: -12 }, { framePeriod: 0.1, hz: [440, 440] }, 100, 100)[0][0].pitch, 57);
});

test("the rows shown cover what was found with room, at least two octaves", () => {
  // A narrow line: two octaves centred on it.
  assert.deepEqual(pitchRange({ hz: [], notes: [{ start: 0, length: 1, pitch: 60 }, { start: 1, length: 1, pitch: 64 }] }), [50, 74]);
  // A wide one: three semitones beyond each end (the curve counts too).
  assert.deepEqual(pitchRange({ hz: [110, 0, 880], notes: [] }), [42, 84]);
  // Transposed with the clip.
  assert.deepEqual(pitchRange({ hz: [], notes: [{ start: 0, length: 1, pitch: 60 }, { start: 1, length: 1, pitch: 64 }] }, 12), [62, 86]);
  // Nothing found: around A3.
  assert.deepEqual(pitchRange({ hz: [0, 0], notes: [] }), [45, 69]);
});

test("the view opens at the closest zoom that fits the whole clip", () => {
  assert.equal(ZOOMS[fittingZoom(1.8, 1100)], 560); // 1008 px
  assert.equal(ZOOMS[fittingZoom(10, 1100)], 100);
  assert.equal(ZOOMS[fittingZoom(600, 1100)], 12); // too long for any: the farthest out
  assert.equal(ZOOMS[fittingZoom(0.5, 1100)], 800);
});
