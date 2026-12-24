// Note editing in the piano roll (ui/src/pianoroll/noteEdits.ts; arranging step 6a). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import {
  copyNotes,
  duplicateNotes,
  joinNotes,
  MIN_NOTE,
  pasteNotes,
  pastePosition,
  quantizeNotes,
  splitNotes,
  swungGridLine,
} from "../../ui/src/pianoroll/noteEdits.ts";
import { barStartAt } from "../../ui/src/pianoroll/bars.ts";
import type { Note } from "../../ui/src/bridge/protocol.ts";

const close = (a: number, b: number) => assert.ok(Math.abs(a - b) < 1e-9, `${a} vs ${b}`);
const note = (pitch: number, start: number, length: number, extra: Partial<Note> = {}): Note => ({ pitch, start, length, velocity: 100, ...extra });

test("copy keeps the selected notes' spacing from the first one; paste puts them at a beat and selects them", () => {
  const notes = [note(60, 1, 1), note(64, 2, 0.5), note(67, 4, 1)];
  const clip = copyNotes(notes, new Set([2, 1]))!;
  assert.deepEqual(clip.notes.map((n) => [n.pitch, n.start]), [[64, 0], [67, 2]]);
  close(clip.length, 3);
  assert.equal(copyNotes(notes, new Set()), null);

  const pasted = pasteNotes(notes, clip, 8);
  assert.equal(pasted.notes.length, 5);
  assert.deepEqual(pasted.select, [3, 4]);
  assert.deepEqual(pasted.notes.slice(3).map((n) => [n.pitch, n.start]), [[64, 8], [67, 10]]);
  assert.deepEqual(notes.length, 3); // the clip's own notes aren't changed in place
});

test("pasting into a vocal clip gives lyric-less notes \"a\"; into an instrument clip, singing details are dropped", () => {
  const fromMidi = copyNotes([note(60, 0, 1)], [0])!;
  assert.equal(pasteNotes([], fromMidi, 0, true).notes[0].lyric, "a");
  const fromVocal = copyNotes([note(60, 0, 1, { lyric: "ka", vibratoDepth: 0.5, glide: 0.1, sounds: [{ alias: "- ka" }], soundsFor: "ka" })], [0])!;
  assert.equal(pasteNotes([], fromVocal, 0, true).notes[0].lyric, "ka"); // vocal to vocal: kept
  assert.deepEqual(pasteNotes([], fromVocal, 2, false).notes[0], { pitch: 60, start: 2, length: 1, velocity: 100 });
});

test("a paste lands at the playhead inside the clip, else after the copied notes, else at the clip's start", () => {
  const region = { start: 0, end: 8 };
  assert.equal(pastePosition(3, region, 5), 3);
  assert.equal(pastePosition(9, region, 5), 5); // playhead past the clip's end
  assert.equal(pastePosition(null, region, 5), 5); // no playhead (the plugin)
  assert.equal(pastePosition(null, { start: 2, end: 8 }, null), 2);
});

test("duplicate puts the copy right after the selection, on the next grid step", () => {
  const notes = [note(60, 0, 1), note(62, 1, 0.5)];
  const d = duplicateNotes(notes, [0, 1], 0.25)!;
  assert.deepEqual(d.notes.slice(2).map((n) => [n.pitch, n.start]), [[60, 1.5], [62, 2.5]]);
  assert.deepEqual(d.select, [2, 3]);
  // A selection that doesn't end on the grid: the copy starts on the step after it.
  const odd = duplicateNotes([note(60, 0, 0.3)], [0], 0.25)!;
  close(odd.notes[1].start, 0.5);
  assert.equal(duplicateNotes(notes, [], 0.25), null);
});

test("split cuts the selected notes the beat falls inside; vocal second parts hold the sound", () => {
  const notes = [
    note(60, 0, 2, { lyric: "ka", vibratoDepth: 0.5, sounds: [{ alias: "- ka" }], soundsFor: "ka" }),
    note(62, 0, 2, { lyric: "sa" }),
    note(64, 3, 1, { lyric: "ta" }),
  ];
  const s = splitNotes(notes, [0, 2], 1, true)!;
  assert.equal(s.notes.length, 4); // note 1 isn't selected, note 2 doesn't contain beat 1
  assert.deepEqual(s.notes.map((n) => [n.pitch, n.start, n.length, n.lyric]), [
    [60, 0, 1, "ka"],
    [60, 1, 1, "+"],
    [62, 0, 2, "sa"],
    [64, 3, 1, "ta"],
  ]);
  assert.equal(s.notes[0].vibratoDepth, 0.5);
  assert.equal(s.notes[1].vibratoDepth, undefined);
  assert.equal(s.notes[1].sounds, undefined);
  assert.deepEqual(s.select, [0, 1, 3]);

  // Instrument notes: no lyric on the second part.
  const plain = splitNotes([note(60, 0, 2)], [0], 0.5, false)!;
  assert.equal(plain.notes[1].lyric, undefined);
  // Too close to an end, or outside every note: nothing to split.
  assert.equal(splitNotes([note(60, 0, 2)], [0], MIN_NOTE / 2, false), null);
  assert.equal(splitNotes([note(60, 0, 2)], [0], 5, false), null);
});

test("join makes one note per pitch from the first start to the last end, gaps filled", () => {
  const notes = [note(60, 2, 1, { lyric: "a" }), note(60, 0, 1, { lyric: "ka", velocity: 80 }), note(64, 0, 1), note(60, 5, 1)];
  const j = joinNotes(notes, [0, 1, 2])!;
  // Pitch 60's selected notes 0 and 1 join (note 3 isn't selected); pitch 64 has one, left alone.
  assert.deepEqual(j.notes.map((n) => [n.pitch, n.start, n.length, n.lyric ?? null]), [
    [60, 0, 3, "ka"],
    [64, 0, 1, null],
    [60, 5, 1, null],
  ]);
  assert.equal(j.notes[0].velocity, 80); // the first note's
  assert.deepEqual(j.select, [0, 1]);
  assert.equal(joinNotes(notes, [0, 2]), null); // no pitch has two
});

test("swing moves every second grid line later, by up to a third of a step", () => {
  close(swungGridLine(0.26, 0.25, 0), 0.25);
  close(swungGridLine(0.26, 0.25, 1), 0.25 + 0.25 / 3); // triplet feel: 2:1
  close(swungGridLine(0.26, 0.25, 0.5), 0.25 + 0.25 / 6);
  close(swungGridLine(0.49, 0.25, 1), 0.5); // even lines stay
  close(swungGridLine(0.49, 0, 1), 0.49); // no grid
  // A clip whose content starts one step into a bar: its own line 0 is an off-beat, so it swings, and
  // its line 1 (an on-beat) doesn't. The same notes as the AI's (song grid).
  close(swungGridLine(0, 1, 1, () => -1), 1 / 3);
  close(swungGridLine(1, 1, 1, () => -1), 1);
  close(swungGridLine(0, 1, 1, () => -2), 0);
});

test("swing counts steps from each bar: in 7/8 and 3/4 no bar starts late", () => {
  const grid = (numerator: number, denominator: number) => ({ bpm: 120, timeSignature: [numerator, denominator] as [number, number] });
  const sevenEight = grid(7, 8); // a beat is an eighth
  const starts = Array.from({ length: 14 }, (_, i) => swungGridLine(i, 1, 1, (b) => barStartAt(sevenEight, 0, b)) - i);
  assert.deepEqual(starts.map((late) => late > 0.1), [0, 1, 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0].map(Boolean));
  close(swungGridLine(3, 1, 1, (b) => barStartAt(grid(3, 4), 0, b)), 3); // bar 2
  // The same with a clip that starts on beat 5 of 7/8: its beat 2 is bar 2.
  close(swungGridLine(2, 1, 1, (b) => barStartAt(sevenEight, 5, b)), 2);
  close(swungGridLine(3, 1, 1, (b) => barStartAt(sevenEight, 5, b)), 3 + 1 / 3);
  // A change of time signature: 4/4, then 3/4 from bar 2.
  const mixed = { ...grid(4, 4), meters: [{ beat: 0, numerator: 4 }, { beat: 4, numerator: 3 }] };
  assert.deepEqual([4, 7, 10].map((b) => barStartAt(mixed, 0, b)), [4, 7, 10]);
  assert.deepEqual([3.9, 6.9, 7.1].map((b) => barStartAt(mixed, 0, b)), [0, 4, 7]);
});

test("quantize at full strength, no swing: as the Q key always did (on the grid, at least a step long)", () => {
  const notes = [note(60, 0.1, 0.1), note(62, 1, 1), note(64, 1.6, 0.3)];
  const q = quantizeNotes(notes, [0, 1, 2], { grid: 0.25, strength: 1, swing: 0 });
  assert.deepEqual(q.notes.map((n) => [n.start, n.length]), [[0, 0.25], [1, 1], [1.5, 0.5]]);
  assert.equal(q.changed, 2);
});

test("quantize strength moves part of the way; swing moves off-beats late; only the chosen notes move", () => {
  const notes = [note(60, 0.3, 0.2), note(62, 0.55, 0.2)];
  const half = quantizeNotes(notes, [0], { grid: 0.25, strength: 0.5, swing: 0 });
  close(half.notes[0].start, 0.275); // halfway from 0.3 toward 0.25
  close(half.notes[0].length, 0.225); // the end moves halfway from 0.5 to 0.5
  assert.equal(half.notes[1], notes[1]);

  const swung = quantizeNotes(notes, [0, 1], { grid: 0.25, strength: 1, swing: 1 });
  close(swung.notes[0].start, 0.25 + 0.25 / 3); // an off-beat 16th, late
  close(swung.notes[1].start, 0.5); // on the beat: stays
  // Strength 0 changes nothing.
  assert.equal(quantizeNotes(notes, [0, 1], { grid: 0.25, strength: 0, swing: 1 }).changed, 0);
});

test("duplicate with no grid puts the copy right where the selection ends; join skips indexes that aren't notes", () => {
  const d = duplicateNotes([note(60, 0.5, 0.3), note(62, 1, 0.2)], [0, 1], 0)!;
  assert.deepEqual(d.notes.slice(2).map((n) => n.pitch), [60, 62]);
  close(d.notes[2].start, 1.2);
  close(d.notes[3].start, 1.7);
  const j = joinNotes([note(60, 0, 1), note(60, 2, 1)], [0, 1, 7])!;
  assert.deepEqual(j.notes.map((n) => [n.pitch, n.start, n.length]), [[60, 0, 3]]);
});

test("quantize keeps strength and swing between 0 and 1; a strength that isn't a number moves nothing", () => {
  const notes = [note(60, 0.3, 0.2), note(62, 0.55, 0.2)];
  const full = quantizeNotes(notes, [0, 1], { grid: 0.25, strength: 1, swing: 0 });
  const clamped = quantizeNotes(notes, [0, 1], { grid: 0.25, strength: 5, swing: -2 });
  assert.deepEqual(clamped.notes, full.notes);
  close(clamped.notes[0].start, 0.25); // onto the grid, straight: as strength 1 and swing 0
  const none = quantizeNotes(notes, [0, 1], { grid: 0.25, strength: Number.NaN, swing: 0 });
  none.notes.forEach((n, i) => {
    close(n.start, notes[i].start);
    close(n.length, notes[i].length);
  });
  assert.equal(none.changed, 0);
});
