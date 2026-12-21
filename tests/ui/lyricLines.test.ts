// The Lyrics panel's lines (ui/src/vocal/lyricLines.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { lineText, lyricLines } from "../../ui/src/vocal/lyricLines.ts";

const note = (start: number, length: number, lyric?: string) => ({ pitch: 60, start, length, velocity: 100, ...(lyric !== undefined ? { lyric } : {}) });
const spb = 0.5; // 120 BPM

test("one line per phrase, in time order across clips", () => {
  const clips = [
    // Out of order on purpose: the panel sorts by time.
    { id: "b", start: 5, length: 2, offset: 0, notes: [note(0, 1, "か"), note(1, 1, "ぜ")] },
    { id: "a", start: 1, length: 4, offset: 0, notes: [note(0, 1, "さ"), note(1, 1, "く"), note(2, 1, "ら"), note(5, 1, "は"), note(6, 1, "な")] },
  ];
  const lines = lyricLines(clips, spb, "ja");
  assert.deepEqual(lines.map((l) => l.text), ["さくら", "はな", "かぜ"]);
  assert.deepEqual(lines[0].notes, [{ clipId: "a", index: 0 }, { clipId: "a", index: 1 }, { clipId: "a", index: 2 }]);
  assert.equal(lines[0].start, 1);
  assert.equal(lines[0].end, 2.5);
  // ら ends at 2.5 s and は starts at 3.5 s: two beats apart, so は な is a line of its own.
  assert.equal(lines[1].start, 3.5);
});

test("a phrase that runs on into the next clip stays one line", () => {
  const clips = [
    { id: "a", start: 1, length: 1, offset: 0, notes: [note(0, 1, "さ"), note(1, 1, "く")] },
    { id: "b", start: 2, length: 1, offset: 0, notes: [note(0, 1, "ら")] },
  ];
  const lines = lyricLines(clips, spb, "ja");
  assert.deepEqual(lines.map((l) => l.text), ["さくら"]);
  assert.deepEqual(lines[0].notes.map((n) => n.clipId), ["a", "a", "b"]);
});

test("a rest note or a gap of a beat ends a line; a shorter gap doesn't; an empty lyric sings \"a\"", () => {
  const clips = [{ id: "a", start: 0, length: 20, offset: 0,
    notes: [note(0, 1, "あ"), note(1.5, 1, "い"), note(3.5, 1, "う"), note(4.5, 1, "R"), note(5.5, 1, "え"), note(6.5, 1, "")] }];
  assert.deepEqual(lyricLines(clips, spb, "ja").map((l) => l.text), ["あい", "う", "え a"]);
});

test("notes outside a clip's visible part are left out; a trimmed clip shifts its notes", () => {
  const clips = [{ id: "a", start: 2, length: 1, offset: 0.5, notes: [note(0, 1, "あ"), note(1, 1, "い"), note(2, 1, "う"), note(3, 1, "え")] }];
  // Offset 0.5 s: content beat 1 plays at 2 s; the clip shows 2..3 s.
  const lines = lyricLines(clips, spb, "ja");
  assert.deepEqual(lines.map((l) => l.text), ["いう"]);
  assert.equal(lines[0].start, 2);
});

test("Japanese lines join syllables; held ones are ー; romaji keeps its spaces", () => {
  assert.equal(lineText(["さ", "く", "ら", "+"], "ja"), "さくらー");
  assert.equal(lineText(["sa", "ku", "ra"], "ja"), "sa ku ra");
  assert.equal(lineText(["き", "ra", "き", "-"], "ja"), "き raきー");
});

test("English lines are words; a word's further syllables are left out", () => {
  assert.equal(lineText(["amazing", "+", "+", "grace"], "en"), "amazing grace");
});

test("the song's tempo map gives the same lines as one tempo in seconds per beat", () => {
  const clips = [{ id: "a", start: 1, length: 4, offset: 0, notes: [note(0, 1, "さ"), note(1, 1, "く"), note(5, 1, "は")] }];
  const fromGrid = lyricLines(clips, { bpm: 120, timeSignature: [4, 4] }, "ja");
  assert.deepEqual(fromGrid, lyricLines(clips, spb, "ja"));
  assert.deepEqual(fromGrid.map((l) => [l.text, l.start, l.end]), [["さく", 1, 2], ["は", 3.5, 4]]);
});

test("a tempo change in the song moves and lengthens the notes after it", () => {
  // 120 bpm for two beats (1 s), then 60 bpm: beat 3 is at 2 s and a beat after it lasts 1 s
  // (at one tempo, 1.5 s to 2 s). The two-beat gap between the notes ends the first line.
  const grid = { bpm: 120, timeSignature: [4, 4] as [number, number], tempos: [{ beat: 0, bpm: 120 }, { beat: 2, bpm: 60 }] };
  const clips = [{ id: "a", start: 0, length: 10, offset: 0, notes: [note(0, 1, "さ"), note(3, 1, "く")] }];
  const lines = lyricLines(clips, grid, "ja");
  assert.deepEqual(lines.map((l) => [l.text, l.start, l.end]), [["さ", 0, 0.5], ["く", 2, 3]]);
});
