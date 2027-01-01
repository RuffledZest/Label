// The notes behind "2 lyrics missing" (ui/src/vocal/findMissing.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { clipsWithMissing, missingNotes, nextClip, onShowMissing, showMissing, silentSounds } from "../../ui/src/vocal/findMissing.ts";

const words = (...lyrics: (string | undefined)[]) => lyrics.map((lyric) => (lyric === undefined ? {} : { lyric }));
const clips = [
  { id: "late", start: 9, notes: words("ぱ") },
  { id: "fine", start: 2, notes: words("さ", undefined) },
  { id: "early", start: 1, notes: words("さ", " ぱ", "ぴ") },
  { id: "muted", start: 0, muted: true, notes: words("ぱ") },
];

test("the notes with a missing lyric, however it was spaced", () => {
  assert.deepEqual(missingNotes(clips[2].notes, ["ぱ", "ぴ"]), [1, 2]);
  assert.deepEqual(missingNotes(clips[1].notes, ["ぱ"]), []);
});

test("recordings that can't be used: each file once, by name, with the lyrics they were for", () => {
  const gone = [{ lyric: "か", file: "C:\\voice\\A3\\か.wav" }, { lyric: "ka", file: "C:\\voice\\A3\\か.wav" }, { lyric: "き", file: "/voice/き.wav" }];
  assert.deepEqual(silentSounds(gone), { count: 2, files: "か.wav, き.wav", lyrics: ["か", "ka", "き"] });
  assert.equal(silentSounds(gone, 1).files, "か.wav, …");
});

test("their clips in time order, without muted ones", () => {
  assert.deepEqual(clipsWithMissing(clips, ["ぱ"]), ["early", "late"]);
});

test("each click goes on to the next clip, then round again", () => {
  assert.equal(nextClip(["a", "b"], null), "a");
  assert.equal(nextClip(["a", "b"], "a"), "b");
  assert.equal(nextClip(["a", "b"], "b"), "a");
  assert.equal(nextClip(["a", "b"], "gone"), "a");
  assert.equal(nextClip([], "a"), undefined);
});

test("the clip's editor is told once: when it opens, or at once if it's open", () => {
  const opened: string[] = [], shown: string[] = [];
  const open = (id: string) => void opened.push(id);
  showMissing(clips, ["ぱ"], open);
  const closeOther = onShowMissing("late", () => shown.push("late"));
  const close = onShowMissing("early", (missing) => shown.push(`early ${missing}`));
  assert.deepEqual(shown, ["early ぱ"]);
  showMissing(clips, ["ぱ"], open);
  assert.deepEqual(opened, ["early", "late"]);
  assert.deepEqual(shown, ["early ぱ", "late"]);
  close();
  closeOther();
  onShowMissing("late", () => shown.push("again"))();
  assert.equal(shown.length, 2);
  showMissing(clips, ["ん"], open); // nowhere: nothing opens
  assert.equal(opened.length, 2);
});
