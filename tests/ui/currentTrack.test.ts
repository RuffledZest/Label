// The current track (ui/src/state/currentTrack.ts): a clicked clip's track, a track just added,
// none once it's deleted. With the default setting it plays MIDI (Session::syncMidiInput).
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { nextCurrentTrack } from "../../ui/src/state/currentTrack.ts";

const track = (id: string, ...clips: string[]) => ({ id, clips: clips.map((c) => ({ id: c })) }) as never;
const tracks = [track("a", "a1", "a2"), track("b", "b1")];

test("clicking a clip makes its track current (the most recent clip wins)", () => {
  assert.equal(nextCurrentTrack(null, tracks, ["a", "b"], ["b1"], true), "b");
  assert.equal(nextCurrentTrack("b", tracks, ["a", "b"], ["b1", "a2"], true), "a");
});

test("an unchanged or emptied selection keeps the current track (a header click chose it)", () => {
  assert.equal(nextCurrentTrack("b", tracks, ["a", "b"], ["a1"], false), "b");
  assert.equal(nextCurrentTrack("b", tracks, ["a", "b"], [], true), "b");
});

test("a track just added becomes current", () => {
  assert.equal(nextCurrentTrack("a", [...tracks, track("c")], ["a", "b"], [], false), "c");
  assert.equal(nextCurrentTrack(null, [track("a")], [], [], false), "a");   // the first in a new song
});

test("a deleted track stops being current; another song starts with none", () => {
  assert.equal(nextCurrentTrack("b", [track("a")], ["a", "b"], [], false), null);
  assert.equal(nextCurrentTrack("a", [track("x"), track("y")], null, [], false), null);
  // Two new tracks at once (a song opened, an undo): no guess.
  assert.equal(nextCurrentTrack(null, [track("x"), track("y")], [], [], false), null);
});
