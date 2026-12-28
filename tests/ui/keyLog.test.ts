// What a key did: its words (ui/src/keys/keyWords.ts) and the list behind the message (keyLog.ts).
// Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import "./hooks/ts-resolve.ts";
import { test } from "node:test";
import assert from "node:assert/strict";

const { actOnKey, noteKey, noticed, keyUses, keyMessages, KEPT } = await import("../../ui/src/keys/keyLog.ts");
const { keyWords } = await import("../../ui/src/keys/keyWords.ts");
const { keyCommands } = await import("../../ui/src/keys/keymap.ts");

const last = () => keyUses.current().at(-1)!;
const song = { loop: false, metronome: true, history: { undo: ["Add Track", "Move Clip"], redo: ["Rename", "Mute"], earlier: 0 }, tracks: [{ id: "a", name: "Teto", mute: true, solo: false }] };

test("a switch says where it goes, not where it was", () => {
  assert.equal(keyWords("toggleLoop", song, null), "Loop on");
  assert.equal(keyWords("toggleMetronome", song, null), "Metronome off");
  assert.equal(keyWords("muteTrack", song, "a"), "Teto: unmuted");
  assert.equal(keyWords("soloTrack", song, "a"), "Teto: solo on");
});

test("undo and redo name the step they take, the nearest one", () => {
  assert.equal(keyWords("undo", song, null), "Undid: Move Clip");
  assert.equal(keyWords("redo", song, null), "Redid: Rename");
  assert.equal(keyWords("undo", { ...song, history: { undo: [], redo: [], earlier: 0 } }, null), "Nothing to undo");
});

test("every command has words, with a song or without", () => {
  for (const c of keyCommands) for (const s of [song, null]) assert.ok(keyWords(c.id, s, null).length > 0, c.id);
});

test("a key that acts is listed, and shown if it is easy to miss", async () => {
  await actOnKey("toolPitch", "P", "Pitch pen", () => {});
  assert.deepEqual([last().chord, last().text, last().shown], ["P", "Pitch pen", true]);
  await actOnKey("toggleMixer", "X", "Mixer", () => {});
  assert.deepEqual([last().text, last().shown], ["Mixer", false]); // the mixer opening says it
});

test("it waits for the action, and leaves the message to Label's own when there is one", async () => {
  await actOnKey("split", "S", "Clips split", async () => {
    await Promise.resolve();
    noticed("Place the playhead inside the clip to split it.");
  });
  assert.deepEqual([last().text, last().shown], ["Place the playhead inside the clip to split it.", false]);
});

test("a save window closed without choosing isn't called saved", async () => {
  await actOnKey("save", "Ctrl+S", "Saved", async () => ({ ok: true, cancelled: true }), "Cancelled");
  assert.deepEqual([last().text, last().shown], ["Cancelled", false]);
});

test("the same key doing the same thing again is one line, counted, and a new message", () => {
  noteKey("toggleLoop", "L", "Loop on");
  const [n, length] = [last().n, keyUses.current().length];
  noteKey("toggleLoop", "L", "Loop on");
  assert.deepEqual([last().times, keyUses.current().length], [2, length]);
  assert.ok(last().n > n);
});

test("the list keeps the newest, and tells who listens", () => {
  let heard = 0;
  const stop = keyUses.subscribe(() => heard++);
  for (let i = 0; i < KEPT + 5; i++) noteKey("undo", "Ctrl+Z", `Undid: ${i}`);
  stop();
  noteKey("undo", "Ctrl+Z", "after");
  assert.equal(heard, KEPT + 5);
  assert.equal(keyUses.current().length, KEPT);
  assert.equal(last().text, "after");
});

test("switched off, the list still goes on", () => {
  keyMessages.set(false);
  noteKey("toolNotes", "N", "Notes tool");
  assert.equal(keyMessages.current(), false);
  assert.equal(last().text, "Notes tool");
  keyMessages.set(true);
});
