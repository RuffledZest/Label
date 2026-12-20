// An audio clip's pitch view (ui/src/pitch/pitch.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { CHROMATIC, curveRuns, scaleOfKey, draggedShift, driftFix, driftsOf, editsFor, fittingZoom, inScale, midiOf, nearestInScale, noteBars, pitchName, pitchRange, shiftAt, shiftsOf, snapped, tunedShift, xOfSource, ZOOMS, type PitchEdit } from "../../ui/src/pitch/pitch.ts";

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

// Editing (part 3): notes moved by edits.
const notes = [
  { start: 0, length: 0.5, pitch: 57.2 },
  { start: 0.5, length: 0.5, pitch: 59.9 },
  { start: 1.2, length: 0.6, pitch: 64 },
];

test("edits and notes go both ways: each note's shift, and the edits for shifted notes", () => {
  const edits: PitchEdit[] = [[0.5, 1.0, 1], [1.2, 1.8, -0.5]];
  assert.deepEqual(shiftsOf(notes, edits), [0, 1, -0.5]);
  assert.deepEqual(editsFor(notes, [0, 1, -0.5]).map((e) => e.map((v) => Math.round(v * 1e6) / 1e6)), edits);
  assert.deepEqual(editsFor(notes, [0, 0, 0]), []);
  // An edit that isn't over a note's exact stretch belongs to no note.
  assert.deepEqual(shiftsOf(notes, [[0.4, 1.0, 2]]), [0, 0, 0]);
});

test("the shift along the recording ramps over 20 ms at each end, and glides between neighbours", () => {
  const edits: PitchEdit[] = [[0.5, 1.0, 1], [1.0, 1.5, -1]];
  assert.equal(shiftAt(edits, 0.4), 0);
  close(shiftAt(edits, 0.5), 0.5);
  assert.equal(shiftAt(edits, 0.75), 1);
  close(shiftAt(edits, 1.0), 0); // halfway from +1 to -1
  assert.equal(shiftAt(edits, 1.25), -1);
  assert.equal(shiftAt(edits, 1.6), 0);
});

test("dragging a note lands it on a whole semitone, or anywhere to the cent with free", () => {
  // Heard at 59.9: one row up lands on 61 (a shift of 1.1), down on 59 (-0.9).
  close(draggedShift(59.9, 0, 1, false), 1.1);
  close(draggedShift(59.9, 0, -1, false), -0.9);
  // Already shifted to 61: another row up, 62.
  close(draggedShift(59.9, 1.1, 1, false), 2.1);
  // Free: as far as dragged, to the cent.
  close(draggedShift(59.9, 0, 0.37, true), 0.37);
  // Not past 24 semitones either way.
  assert.equal(draggedShift(60, 0, 40, false), 24);
  // Snapping the note to its nearest semitone.
  close(snapped(59.9), 0.1);
  close(snapped(57.2), -0.2);
});

test("bars and curve show the notes where they sound after their edits", () => {
  const bars = noteBars(plain, notes, 100, 400, [0, 1, 0]);
  close(bars[1].pitch, 60.9);
  assert.equal(bars[1].shift, 1);
  assert.equal(bars[1].index, 1);
  const runs = curveRuns(plain, { framePeriod: 0.25, hz: [220, 220, 220, 220] }, 100, 400, [[0.5, 1.0, 1]]);
  // Frames at 0, 0.25, 0.5 (the edit's start: halfway up the ramp) and 0.75 s.
  assert.deepEqual(runs[0].map((p) => Math.round(p.pitch * 100) / 100), [57, 57, 57.5, 58]);
});

test("edits that aren't over a found note are kept when notes move, unless a note's edit overlaps them", () => {
  const phrase: PitchEdit = [1.85, 2.4, 2]; // after the last note, from the assistant say
  const overlapping: PitchEdit = [0.4, 0.6, 1]; // across the first two notes
  assert.deepEqual(editsFor(notes, [0, 1, 0], [phrase]).map((e) => e[0]), [0.5, 1.85]);
  assert.deepEqual(editsFor(notes, [0, 1, 0], [overlapping]).map((e) => e[0]), [0.5]);
  // A note's own old edit is replaced, not kept twice.
  assert.deepEqual(editsFor(notes, [0, 2, 0], [[0.5, 1.0, 1]]), [[0.5, 1.0, 2]]);
});

// Part 4: tuning to a scale, by an amount.

const cMajor = { name: "Major", root: 0, steps: [0, 2, 4, 5, 7, 9, 11] };
const aMinor = { name: "Minor", root: 9, steps: [0, 2, 3, 5, 7, 8, 10] };

test("notes are in a scale or not, from its root", () => {
  assert.ok(inScale(cMajor, 60) && inScale(cMajor, 64) && !inScale(cMajor, 61));
  assert.ok(inScale(aMinor, 57) && inScale(aMinor, 60) && !inScale(aMinor, 61)); // A, C in; C♯ out
  assert.ok(inScale(CHROMATIC, 61));
  assert.ok(inScale(cMajor, -12 + 60) && inScale(cMajor, 72));
});

test("the nearest note of the scale; a tie goes down", () => {
  assert.equal(nearestInScale(cMajor, 61.2), 62); // C♯ isn't in C major: D is nearer than C
  assert.equal(nearestInScale(cMajor, 60.9), 60); // 61 is out; C (0.9 away) beats D (1.1)
  assert.equal(nearestInScale(cMajor, 61), 60); // as near to C as to D: down
  assert.equal(nearestInScale(CHROMATIC, 61.4), 61);
});

test("tuning by an amount moves a note that much of the way to the scale's nearest note", () => {
  // Sung at 61.2 in C major: D (62) is 0.8 away.
  assert.equal(tunedShift(cMajor, 61.2, 0, 1), 0.8);
  assert.equal(tunedShift(cMajor, 61.2, 0, 0.5), 0.4);
  // Already moved to 61.6 (shift 0.4): tuned from there.
  assert.equal(tunedShift(cMajor, 61.2, 0.4, 1), 0.8);
  // Chromatic, 100%: the nearest semitone.
  assert.equal(tunedShift(CHROMATIC, 59.9, 0, 1), 0.1);
  assert.equal(tunedShift(CHROMATIC, 59.9, 0, 0), 0);
});

test("a note dragged onto a semitone is already in tune: tuning leaves its shift as it is", () => {
  // A voice found at 60.237, dragged a row up: on 61 exactly, shift 0.763.
  const dragged = draggedShift(60.237, 0, 1, false);
  assert.equal(dragged, 0.763);
  assert.equal(tunedShift(CHROMATIC, 60.237, dragged, 1), dragged);
  assert.equal(tunedShift(CHROMATIC, 60.237, dragged, 0.5), dragged);
  // Never past the ±24 semitones a clip's edits allow.
  assert.equal(tunedShift(cMajor, 30.6, 24, 1), 24);
});

// A slow drift (40 cents either way, every 2 s) and a vibrato (50 cents, 5.5 Hz) around A3, every
// 5 ms for 2 s: the same as the engine's test (tests/unit/PitchRenderTests.cpp, "pitch drift").
const FRAME = 0.005;
const slow = (t: number) => 0.4 * Math.sin(2 * Math.PI * 0.5 * t);
const wobbly = Array.from({ length: 400 }, (_, i) => 440 * 2 ** ((57 + slow(i * FRAME) + 0.5 * Math.sin(2 * Math.PI * 5.5 * i * FRAME) - 69) / 12));
for (let i = 240; i < 244; i++) wobbly[i] = 0; // a dropout inside

test("flattening drift pulls the slow wander to the note's centre and leaves vibrato", () => {
  const full = driftFix([[0.2, 1.8, 0, 1]], wobbly, FRAME);
  const half = driftFix([[0.2, 1.8, 0, 0.5]], wobbly, FRAME);
  const centre = full[200] + slow(1.0);
  assert.ok(Math.abs(centre) < 0.1, `centre ${centre}`);
  for (let i = 100; i < 300; i++) {
    close(full[i], centre - slow(i * FRAME), 0.05);
    close(half[i], 0.5 * (centre - slow(i * FRAME)), 0.03);
  }
  assert.equal(full[20], 0);
  assert.equal(full[38], 0); // where the ramp in starts (0.19 s)
  assert.equal(full[362], 0); // where the ramp out ends (1.81 s)
  for (let i = 1; i < full.length; i++) assert.ok(Math.abs(full[i] - full[i - 1]) <= 0.1, `a step at frame ${i}`);
  assert.equal(full[380], 0);
  // Nothing flattens without drift; nothing voiced, nothing to flatten.
  assert.ok(driftFix([[0.2, 1.8, 1]], wobbly, FRAME).every((v) => v === 0));
  assert.ok(driftFix([[0.2, 1.8, 0, 1]], wobbly.map(() => 0), FRAME).every((v) => v === 0));
});

test("the view's flattening is the engine's: the same figures for the same pitch", () => {
  // Read from the engine's driftFix for this input (PitchRenderTests "the same figures"): a change
  // to either side's maths must change both.
  const full = driftFix([[0.2, 1.8, 0, 1]], wobbly, FRAME);
  const figures = [-0.080636, -0.161272, -0.243447, -0.36634, 0.013643, 0.209683, 0.394256, 0.256793, 0.085598];
  [39, 40, 41, 100, 200, 241, 300, 359, 361].forEach((i, k) => close(full[i], figures[k], 1e-4));
});

test("a note's drift goes both ways with its edit; flattening alone is an edit", () => {
  const edits: PitchEdit[] = [[0.5, 1.0, 1, 0.75], [1.2, 1.8, 0, 1]];
  assert.deepEqual(shiftsOf(notes, edits), [0, 1, 0]);
  assert.deepEqual(driftsOf(notes, edits), [0, 0.75, 1]);
  assert.deepEqual(editsFor(notes, [0, 1, 0], [], [0, 0.75, 1]).map((e) => e.map((v) => Math.round(v * 1e6) / 1e6)), edits);
  // No drift: three values, as before; neither moved nor flattened: no edit.
  assert.deepEqual(editsFor(notes, [0, 1, 0], [], [0, 0, 0]).map((e) => e.length), [3]);
  assert.deepEqual(editsFor(notes, [0, 0, 0], [], [0, 0, 0]), []);
});

test("the curve shows a flattened note held on its centre", () => {
  const runs = curveRuns({ ...plain, sourceLength: 2 }, { framePeriod: FRAME, hz: wobbly.map((hz, i) => (hz > 0 ? hz : 440 * 2 ** ((57 + slow(i * FRAME) - 69) / 12))) }, 100, 400, [[0.2, 1.8, 0, 1]]);
  const points = runs.flat().filter((p) => p.x >= 50 && p.x <= 150);
  // Vibrato (±50 cents) is left; the ±40-cent wander isn't: everything within 0.5 + a little.
  const lo = Math.min(...points.map((p) => p.pitch));
  const hi = Math.max(...points.map((p) => p.pitch));
  assert.ok(hi - lo < 1.1 && hi - lo > 0.9, `${lo}..${hi}`);
});

test("the view's scale is the song's key: Chromatic when there's none or one it doesn't know", () => {
  assert.deepEqual(scaleOfKey(null), CHROMATIC);
  assert.deepEqual(scaleOfKey({ root: 9, scale: "Minor" }), { name: "Minor", root: 9, steps: [0, 2, 3, 5, 7, 8, 10] });
  assert.deepEqual(scaleOfKey({ root: 2, scale: "Dorian" }), CHROMATIC);
  assert.ok(inScale(scaleOfKey({ root: 9, scale: "Minor" }), 60) && !inScale(scaleOfKey({ root: 9, scale: "Minor" }), 61));
});
