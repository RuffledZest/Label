import assert from "node:assert/strict";
import test from "node:test";
import type { Note } from "../../ui/src/bridge/protocol.ts";
import { shiftLyrics } from "../../ui/src/vocal/shiftLyrics.ts";

/** One-beat notes singing these, end to end ("." is a beat of rest: the phrase ends). */
const sing = (words: string): Note[] =>
  words.split(" ").flatMap((lyric, i) => (lyric === "." ? [] : [{ pitch: 60 + i, start: i, length: 1, velocity: 100, lyric }]));
const words = (notes: Note[]) => [...notes].sort((a, b) => a.start - b.start).map((n) => n.lyric).join(" ");

test("one note chosen: its phrase's words from there on move to the next note", () => {
  // "sa" should have been held for a second note: ku and ra came one early.
  const r = shiftLyrics(sing("sa ku ra + . ha na"), [1], 1)!;
  assert.equal(words(r.notes), "sa + ku ra ha na");
  assert.deepEqual(r.select, [1, 2, 3]);
  assert.deepEqual(r.notes.map((n) => n.pitch), [60, 61, 62, 63, 65, 66]); // the notes stay
});

test("a last word with no note left gets half of the last note", () => {
  const r = shiftLyrics(sing("sa ku ra"), [0], 1)!;
  assert.equal(words(r.notes), "+ sa ku ra");
  assert.deepEqual(r.notes.slice(2).map((n) => [n.start, n.length, n.pitch]), [[2, 0.5, 62], [2.5, 0.5, 62]]);
  assert.deepEqual(r.select, [0, 1, 2, 3]);
});

test("earlier: the first word goes and the last note holds", () => {
  const r = shiftLyrics(sing("sa a ku ra . ha"), [1], -1)!;
  assert.equal(words(r.notes), "sa ku ra + ha");
});

test("several chosen: only those, in time order whatever order they're in", () => {
  const notes = sing("a b c d e").reverse();
  const r = shiftLyrics(notes, [3, 2, 1], -1)!; // b c d
  assert.equal(words(r.notes), "a c d + e");
});

test("a rest ends the phrase", () => {
  assert.equal(words(shiftLyrics(sing("a b + R c"), [0], 1)!.notes), "+ a b R c");
});

test("the sounds picked for a word go along with it, the note's vibrato stays", () => {
  const notes = sing("a b +");
  notes[0] = { ...notes[0], vibratoDepth: 1, sounds: [{ sound: "a R" }], soundsFor: "a" };
  const r = shiftLyrics(notes, [0], 1)!;
  assert.deepEqual(r.notes[1].sounds, [{ sound: "a R" }]);
  assert.equal(r.notes[1].soundsFor, "a");
  assert.equal(r.notes[1].vibratoDepth, undefined);
  assert.equal(r.notes[0].vibratoDepth, 1);
  assert.equal("sounds" in r.notes[0], false);
});

test("nothing to move: a phrase's last note, notes without words, nothing chosen", () => {
  assert.equal(shiftLyrics(sing("a b"), [1], 1), null);
  assert.equal(shiftLyrics(sing("+ +"), [0, 1], 1), null);
  assert.equal(shiftLyrics(sing("a b"), [], -1), null);
});
