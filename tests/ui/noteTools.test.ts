import assert from "node:assert/strict";
import test from "node:test";
import type { Note } from "../../ui/src/bridge/protocol.ts";
import { CHORDS, chop, chordPitches, humanize, legato, makeChords, reverse, strum } from "../../ui/src/pianoroll/noteTools.ts";
import { fillRow, shiftRow } from "../../ui/src/pianoroll/steps.ts";
import { scaleOfKey } from "../../ui/src/pitch/pitch.ts";

const note = (pitch: number, start: number, length = 1, velocity = 100): Note => ({ pitch, start, length, velocity });
const chord = (id: string) => CHORDS.find((c) => c.id === id)!;
const C = scaleOfKey({ root: 0, scale: "Major" });
const none = scaleOfKey(null);
const near = (a: number, b: number) => assert.ok(Math.abs(a - b) < 1e-6, `${a} is not ${b}`);

test("a chord in the key takes the key's notes: C is major, D minor, B diminished", () => {
  assert.deepEqual(chordPitches(chord("key"), 60, C), [60, 64, 67]);
  assert.deepEqual(chordPitches(chord("key"), 62, C), [62, 65, 69]);
  assert.deepEqual(chordPitches(chord("key"), 71, C), [71, 74, 77]);
  assert.deepEqual(chordPitches(chord("key7"), 67, C), [67, 71, 74, 77]);
  assert.deepEqual(chordPitches(chord("minor7"), 60, none), [60, 63, 67, 70]);
  assert.deepEqual(chordPitches(chord("major"), 122, none), [122, 126]); // the keyboard ends at 127
});

test("a chord in the key is all in the key, on a note outside it too", () => {
  assert.deepEqual(chordPitches(chord("key"), 63, C), [62, 65, 69]); // D sharp: D minor, not D sharp, F and A
  assert.deepEqual(chordPitches(chord("key7"), 61, C), [60, 64, 67, 71]);
  assert.deepEqual(makeChords([note(63, 0)], [0], chord("key"), C)!.notes, [note(62, 0), note(65, 0), note(69, 0)]);
});

test("notes become chords as long and loud as they were; a note that is there isn't doubled", () => {
  const notes = [note(60, 0, 2, 80), note(64, 0, 2), note(62, 2)];
  const made = makeChords(notes, [0], chord("major"), none)!;
  assert.deepEqual(made.notes, [...notes, note(67, 0, 2, 80)]);
  assert.deepEqual(made.select.sort(), [0, 1, 3]);
  assert.equal(makeChords([note(60, 0), note(67, 0)], [0], chord("fifth"), none), null);
});

test("a root that moves onto a note of the key already there becomes that note", () => {
  const made = makeChords([note(60, 0), note(61, 0), note(50, 4)], [0, 1], chord("key"), C)!;
  assert.deepEqual(made.notes, [note(60, 0), note(50, 4), note(64, 0), note(67, 0)]);
  assert.deepEqual(made.select.sort(), [0, 2, 3]);
  const alone = makeChords([note(60, 0), note(61, 0)], [1], chord("key"), C)!; // only the C#: the C there is its root
  assert.deepEqual(alone.notes, [note(60, 0), note(64, 0), note(67, 0)]);
});

test("legato: each note reaches the next, chords together, and the last keeps its length", () => {
  const notes = [note(60, 0, 0.5), note(64, 0, 3), note(62, 2, 0.25), note(50, 1, 1)];
  assert.deepEqual(legato(notes, [0, 1, 2])!.notes.map((n) => n.length), [2, 2, 0.25, 1]); // the fourth isn't selected
  assert.equal(legato([note(60, 0, 1), note(62, 1, 1)], [0, 1]), null);
});

test("strum: from the lowest up, ending where they did; single notes stay", () => {
  const s = strum([note(67, 0), note(60, 0), note(64, 0), note(72, 2)], [0, 1, 2, 3], 0.05)!.notes;
  near(s[1].start, 0);
  near(s[2].start, 0.05);
  near(s[0].start, 0.1);
  s.slice(0, 3).forEach((n) => near(n.start + n.length, 1));
  assert.deepEqual(s[3], note(72, 2));
  assert.equal(strum([note(60, 0), note(62, 1)], [0, 1]), null);
});

test("reverse keeps the place and the lengths", () => {
  assert.deepEqual(reverse([note(60, 1, 1), note(62, 2, 0.5), note(64, 2.5, 1.5)], [0, 1, 2])!.notes, [note(60, 3, 1), note(62, 2.5, 0.5), note(64, 1, 1.5)]);
  assert.equal(reverse([note(60, 1)], [0]), null);
});

test("chop: pieces of a step, the rest at the end, and no sliver", () => {
  const c = chop([note(60, 0.5, 1.25), note(62, 0, 4)], [0], 0.5)!;
  assert.deepEqual(c.notes.map((n) => [n.pitch, n.start, n.length]), [[60, 0.5, 0.5], [60, 1, 0.5], [60, 1.5, 0.25], [62, 0, 4]]);
  assert.deepEqual(c.select, [0, 1, 2]);
  const sliver = chop([note(60, 0, 1.03)], [0], 0.5)!.notes;
  assert.equal(sliver.length, 2);
  near(sliver[1].length, 0.53);
  assert.equal(chop([note(60, 0, 0.5)], [0], 0.5), null);
});

test("humanize stays small, and in range", () => {
  const h = humanize([note(60, 0, 1, 125), note(62, 1), note(64, 2)], [0, 1], () => 1)!.notes;
  near(h[0].start, 1 / 40);
  assert.equal(h[0].velocity, 127);
  assert.equal(h[1].velocity, 110);
  assert.deepEqual(h[2], note(64, 2));
  assert.equal(humanize([note(60, 0)], [0], () => 0)!.notes[0].start, 0); // never before the clip
});

/** Returns the given numbers in turn, over and over: humanize draws a start, then a loudness, per note. */
const draws = (...values: number[]) => {
  let k = 0;
  return () => values[k++ % values.length];
};

test("humanize: two touching notes of one pitch moving towards each other don't overlap", () => {
  const h = humanize([note(60, 0), note(60, 1)], [0, 1], draws(1, 0.5, 0, 0.5))!.notes;
  near(h[0].start, 1 / 40);
  near(h[1].start, 1 - 1 / 40);
  near(h[0].start + h[0].length, h[1].start); // the first ends where the second now starts
  near(h[1].length, 1);
});

test("humanize: a selected note runs up to an unselected one of its pitch and no further", () => {
  const h = humanize([note(60, 0), note(60, 1)], [0], draws(1, 0.5))!.notes;
  near(h[0].start, 1 / 40);
  near(h[0].start + h[0].length, 1);
  assert.deepEqual(h[1], note(60, 1)); // not selected: as it was
  const back = humanize([note(60, 0), note(60, 1)], [1], draws(0, 0.5))!.notes;
  assert.equal(back[1].start, 1); // held back: it would have started inside the unselected note
  assert.deepEqual(back[0], note(60, 0));
});

test("humanize: notes of other pitches don't hold a note back", () => {
  const h = humanize([note(60, 0), note(62, 1)], [0, 1], draws(1, 0.5))!.notes;
  near(h[0].start, 1 / 40);
  assert.equal(h[0].length, 1);
  near(h[1].start, 1 + 1 / 40);
});

test("humanize: an overlap that was there before doesn't get longer", () => {
  const h = humanize([note(60, 0, 1.5), note(60, 1)], [0], draws(1, 0.5))!.notes;
  assert.equal(h[0].start, 0);
  assert.equal(h[0].length, 1.5);
  const two = humanize([note(60, 0, 1.5), note(60, 1)], [0, 1], draws(1, 0.5, 0, 0.5))!.notes;
  assert.equal(two[0].start, 0);
  assert.equal(two[1].start, 1);
});

test("humanize keeps each pitch's notes in order, with no new overlaps, in fast runs", () => {
  let seed = 7;
  const random = () => ((seed = (seed * 1103515245 + 12345) % 2 ** 31) / 2 ** 31);
  // Runs of 32nd and 16th notes (1/8 and 1/16 beat apart, MIN_NOTE is 1/16), some touching, some with a gap,
  // on two pitches, with a chord's worth of notes starting together.
  const notes: Note[] = [];
  for (let k = 0; k < 32; k++) notes.push(note(60, k / 8, k % 3 ? 1 / 8 : 1 / 16));
  for (let k = 0; k < 32; k++) notes.push(note(62, k / 16, 1 / 16));
  notes.push(note(64, 1, 0.5), note(64, 1, 0.5));
  for (let trial = 0; trial < 200; trial++) {
    const selected = notes.map((_, i) => i).filter(() => random() < 0.7);
    const h = humanize(notes, selected, random)!.notes;
    assert.equal(h.length, notes.length);
    notes.forEach((n, i) => {
      if (!selected.includes(i)) return assert.deepEqual(h[i], n, `note ${i} isn't selected`);
      assert.ok(Math.abs(h[i].start - n.start) <= 1 / 40 + 1e-9, `note ${i} moved too far`);
      assert.ok(h[i].length >= Math.min(n.length, 1 / 16) - 1e-9, `note ${i} is too short`);
      assert.ok(h[i].start >= 0);
    });
    for (const pitch of [60, 62, 64]) {
      const row = notes.map((_, i) => i).filter((i) => notes[i].pitch === pitch);
      for (let k = 1; k < row.length; k++) {
        const [a, b] = [row[k - 1], row[k]];
        assert.ok(h[a].start <= h[b].start + 1e-9, `pitch ${pitch}: notes ${a} and ${b} swapped`);
        const wasApart = notes[a].start + notes[a].length <= notes[b].start + 1e-9;
        if (wasApart) assert.ok(h[a].start + h[a].length <= h[b].start + 1e-9, `pitch ${pitch}: note ${a} runs into ${b}`);
      }
    }
  }
});

test("a drum's row filled every so many steps, on the song's beats, inside the clip", () => {
  const g = { step: 0.25, origin: 0 };
  const filled = fillRow([note(36, 0.25), note(38, 0.25), note(36, 9)], 36, 4, 0, 4, g);
  assert.deepEqual(filled.filter((n) => n.pitch === 36).map((n) => n.start), [9, 0, 1, 2, 3]);
  assert.equal(filled.filter((n) => n.pitch === 38).length, 1);
  // A clip that starts a step into the beat: the hits are still on the song's beats.
  assert.deepEqual(fillRow([], 36, 4, 0, 2, { step: 0.25, origin: 0.25 }).map((n) => n.start), [0.75, 1.75]);
});

test("a drum's row moved by a step goes round, and keeps its feel", () => {
  const g = { step: 0.25, origin: 0 };
  const row = shiftRow([note(36, 0), note(36, 0.77), note(38, 0)], 36, 1, 0, 1, g);
  near(row[0].start, 0.25);
  near(row[1].start, 0.02);
  assert.equal(row[2].start, 0);
  near(shiftRow([note(36, 0)], 36, -1, 0, 1, g)[0].start, 0.75);
});
