// The chat panel's activity lines for every tool the assistant can use
// (ui/src/assistant/describeTool.ts): the cases tests/ui/assistant.test.ts doesn't cover.
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { describeTool } from "../../ui/src/assistant/describeTool.ts";

test("reading the song reads as looking, not changing", () => {
  assert.equal(describeTool("get_song", {}), "Looked at the song");
  assert.equal(describeTool("get_notes", { clip_id: "3" }), "Read a clip's notes");
  assert.equal(describeTool("get_effect", {}), "Looked at an effect");
});

test("song settings: the time signature, with a ? for a missing number", () => {
  assert.equal(describeTool("set_time_signature", { numerator: 6, denominator: 8 }), "Set the time signature to 6/8");
  assert.equal(describeTool("set_time_signature", { numerator: 3 }), "Set the time signature to 3/?");
  assert.equal(describeTool("set_time_signature", {}), "Set the time signature to ?/?");
});

test("tracks: adding a bus or a preset, renaming, deleting and colouring", () => {
  assert.equal(describeTool("add_track", { kind: "bus", name: "Verb" }), "Added a bus “Verb”");
  assert.equal(describeTool("add_track", { kind: "instrument", preset: "pad", name: "Wash" }), "Added a pad track “Wash”");
  assert.equal(describeTool("rename_track", { track_id: "2", name: "Lead" }), "Renamed a track to “Lead”");
  assert.equal(describeTool("delete_track", { track_id: "2" }), "Deleted a track");
  assert.equal(describeTool("set_track_colour", { colour: "#ff0000" }), "Changed a track's colour");
});

test("folders: one track reads in the singular, and moving before another track", () => {
  assert.equal(describeTool("add_folder", { name: "Vox", track_ids: ["1"] }), "Added a folder “Vox” holding 1 track");
  assert.equal(describeTool("add_folder", { track_ids: [] }), "Added a folder");
  assert.equal(describeTool("move_track", { track_id: "1", before_track_id: "4" }), "Moved a track");
});
