import assert from "node:assert/strict";
import test from "node:test";
import type { Note } from "../../ui/src/bridge/protocol.ts";
import { addBreaths } from "../../ui/src/vocal/breaths.ts";
import { lyricLines } from "../../ui/src/vocal/lyricLines.ts";
import { shiftLyrics } from "../../ui/src/vocal/shiftLyrics.ts";

const note = (start: number, length: number, lyric: string, pitch = 60): Note => ({ pitch, start, length, velocity: 100, lyric });
/** 120 BPM: a breath of 0.4 s is 0.8 beats. */
const HALF = 0.5;
const added = (r: ReturnType<typeof addBreaths>) => r!.select.map((i) => r!.notes[i]);

test("a breath fills the end of the rest before each phrase, at the next note's pitch", () => {
  const notes = [note(2, 1, "a"), note(3, 1, "b"), note(4.5, 1, "c", 67), note(8, 1, "d")];
  const r = addBreaths(notes, [0, 1, 2, 3], HALF);
  const got = added(r).map((n) => [Number(n.start.toFixed(3)), Number(n.length.toFixed(3)), n.pitch, n.lyric]);
  assert.deepEqual(got, [[1.2, 0.8, 60, "br"], [4, 0.5, 67, "br"], [7.2, 0.8, 60, "br"]]);
  assert.deepEqual(r!.notes.slice(0, 4), notes); // the singing is as it was
});

test("no room: at the clip's start, in a rest too short to hear, after another breath", () => {
  assert.equal(addBreaths([note(0, 1, "a")], [0], HALF), null);
  assert.equal(addBreaths([note(4, 1, "a")], [0], HALF, 4), null);
  assert.equal(addBreaths([note(0, 1, "a"), note(1.1, 1, "b"), note(2.1, 1, "c")], [1, 2], HALF), null);
  assert.equal(addBreaths([note(0, 1, "a"), note(1, 1, "br"), note(2, 1, "b")], [2], HALF), null);
});

test("one note sung straight on: the breath comes out of the note before", () => {
  const r = addBreaths([note(0, 1.5, "a"), note(1.5, 1, "b")], [1], HALF)!;
  assert.equal(r.notes[0].length, 1);
  assert.deepEqual([added(r)[0].start, added(r)[0].length], [1, 0.5]);
  assert.equal(addBreaths([note(0, 0.5, "a"), note(0.5, 1, "b")], [1], HALF), null); // too short to share
});

test("adding twice adds one", () => {
  const once = addBreaths([note(0, 1, "a"), note(3, 1, "b")], [1], HALF)!;
  assert.equal(addBreaths(once.notes, [1], HALF), null);
});

test("a breath isn't a word: the Lyric sheet leaves it out, and words don't move across it", () => {
  const notes = [note(0, 1, "さ"), note(1, 1, "く"), note(2, 0.5, "br"), note(2.5, 1, "ら")];
  const lines = lyricLines([{ id: "c", start: 0, length: 8, offset: 0, notes }], 0.5, "ja");
  assert.deepEqual(lines.map((l) => l.text), ["さく", "ら"]);
  assert.deepEqual(shiftLyrics(notes, [0], -1)!.notes.map((n) => n.lyric), ["く", "+", "br", "ら"]);
});
