// The chat panel's plain-English record of what the assistant did (ui/src/assistant/describeTool.ts).
import { test } from "node:test";
import assert from "node:assert/strict";
import { barOf, describeTool, readsOnly } from "../../ui/src/assistant/describeTool.ts";

test("positions read as bars, counted from 1", () => {
  assert.equal(barOf(0), "bar 1");
  assert.equal(barOf(8), "bar 3");
  assert.equal(barOf(9), "bar 3, beat 2");
  assert.equal(barOf(6, 3), "bar 3");
});

test("each change reads as what happened to the song", () => {
  assert.equal(describeTool("add_track", { kind: "instrument", preset: "bass", name: "AI Bass" }), "Added a bass track “AI Bass”");
  assert.equal(describeTool("add_track", { kind: "vocal" }), "Added a vocal track");
  assert.equal(describeTool("add_midi_clip", { track_id: "1", start_beat: 16, length_beats: 8 }), "Added a clip at bar 5, 2 bars long");
  assert.equal(describeTool("add_midi_clip", { start_beat: 0, length_beats: 4 }), "Added a clip at bar 1, 1 bar long");
  assert.equal(describeTool("set_notes", { notes: [{}, {}, {}] }), "Wrote 3 notes");
  assert.equal(describeTool("set_tempo", { bpm: 92 }), "Set the tempo to 92 BPM");
  assert.equal(describeTool("set_volume", { track_id: "master", db: -3 }), "Set the master volume to -3 dB");
  assert.equal(describeTool("set_volume", { track_id: "4", db: 2 }), "Set a track's volume to +2 dB");
  assert.equal(describeTool("set_pan", { pan: -0.3 }), "Panned a track 30% left");
  assert.equal(describeTool("set_pan", { pan: 0 }), "Panned a track to the centre");
  assert.equal(describeTool("add_effect", { track_id: "master", effect: "limiter" }), "Added Limiter to the master");
  assert.equal(describeTool("add_send", {}), "Sent a track to a new bus");
  assert.equal(describeTool("set_lyrics", { text: "さくら" }), "Set the lyrics “さくら”");
  assert.equal(describeTool("add_folder", { name: "Drums", track_ids: ["1", "2"] }), "Added a folder “Drums” holding 2 tracks");
  assert.equal(describeTool("add_folder", {}), "Added a folder");
  assert.equal(describeTool("move_track", { track_id: "1", into_folder_id: "9" }), "Moved a track into a folder");
  assert.equal(describeTool("move_track", { track_id: "1" }), "Moved a track to the end");
  assert.equal(describeTool("unpack_folder", { folder_id: "9" }), "Unpacked a folder (its tracks stay)");
});

test("odd or missing arguments still read sensibly", () => {
  assert.equal(describeTool("set_tempo", { bpm: "fast" }), "Set the tempo");
  assert.equal(describeTool("set_notes", {}), "Wrote 0 notes");
  assert.equal(describeTool("something_new", {}), "Used something new");
});

test("reading tools are left out of the activity list", () => {
  assert.ok(readsOnly("get_song"));
  assert.ok(!readsOnly("set_notes"));
});

test("lanes and takes read in plain words", () => {
  assert.equal(describeTool("set_lane", { lane: "cc64" }, 4), "Drew a clip's sustain pedal lane");
  assert.equal(describeTool("set_lane", { lane: "cc74" }, 4), "Drew a clip's CC 74 lane");
  assert.equal(describeTool("choose_take", { action: "delete", take: 2 }, 4), "Deleted take 2 of a clip");
  assert.equal(describeTool("choose_take", { action: "keep_only" }, 4), "Kept only the playing take of a clip");
});

test("an instrument track without a preset takes 'an', not 'a'", () => {
  assert.equal(describeTool("add_track", { kind: "instrument" }), "Added an instrument track");
  assert.equal(describeTool("add_track", { name: "Synth" }), "Added an instrument track “Synth”");
  assert.equal(describeTool("add_track", { kind: "instrument", preset: "keys" }), "Added a keys track");
});
