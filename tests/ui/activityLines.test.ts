// The chat panel's activity lines for every tool the assistant can use
// (ui/src/assistant/describeTool.ts): the cases tests/ui/assistant.test.ts doesn't cover.
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { describeTool, readsOnly } from "../../ui/src/assistant/describeTool.ts";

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

test("tempo changes, sections and copied bars say where", () => {
  assert.equal(describeTool("set_tempo", { bpm: 90, from_bar: 9 }), "Set the tempo to 90 BPM from bar 9");
  assert.equal(describeTool("set_tempo", { bpm: 90, from_bar: 1 }), "Set the tempo to 90 BPM");
  assert.equal(describeTool("remove_tempo_change", { at_bar: 9 }), "Removed the tempo change at bar 9");
  assert.equal(describeTool("set_marker", { name: "Chorus", at_bar: 9 }), "Marked bar 9 as “Chorus”");
  assert.equal(describeTool("set_marker", {}), "Marked a bar");
  assert.equal(describeTool("edit_section", { marker: "Verse", action: "duplicate" }), "Duplicated the section “Verse”");
  assert.equal(describeTool("edit_section", { marker: "Verse", action: "delete" }), "Deleted the section “Verse”");
  assert.equal(describeTool("edit_section", { marker: "Verse", action: "move", before: "Outro" }), "Moved the section “Verse” before “Outro”");
  assert.equal(describeTool("edit_section", { marker: "Verse", action: "move" }), "Moved the section “Verse” to the end");
  assert.equal(describeTool("duplicate_bars", { from_bar: 1, to_bar: 4, to: 9 }), "Copied bars 1 to 4 to bar 9");
  assert.equal(describeTool("duplicate_bars", { from_bar: 3, to_bar: 3, to: 9 }), "Copied bar 3 to bar 9");
});

test("edited notes: what was added, changed and removed", () => {
  assert.equal(describeTool("edit_notes", { add: [{}, {}], remove: [4] }), "Edited a clip's notes (2 added, 1 removed)");
  assert.equal(describeTool("edit_notes", {}), "Edited a clip's notes");
  assert.equal(describeTool("transform_notes", { legato: true }), "Reworked notes (pitch, timing or loudness)");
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

test("clips: lengths and positions follow the song's bars", () => {
  assert.equal(describeTool("add_midi_clip", { start_beat: 6, length_beats: 6 }, 3), "Added a clip at bar 3, 2 bars long");
  assert.equal(describeTool("add_midi_clip", { start_beat: 1, length_beats: 2 }), "Added a clip at bar 1, beat 2, 0.5 bars long");
  assert.equal(describeTool("add_midi_clip", {}), "Added a clip");
  assert.equal(describeTool("move_clip", { start_beat: 12 }, 3), "Moved a clip to bar 5");
  assert.equal(describeTool("move_clip", {}), "Moved a clip");
  assert.equal(describeTool("delete_clip", { clip_id: "7" }), "Deleted a clip");
});

test("notes and lyrics: one note in the singular, and the singing language", () => {
  assert.equal(describeTool("set_notes", { notes: [{}] }), "Wrote 1 note");
  assert.equal(describeTool("set_notes", { notes: "lots" }), "Wrote 0 notes");
  assert.equal(describeTool("set_language", { language: "en" }), "Made a vocal sing in English");
  assert.equal(describeTool("set_language", { language: "ja" }), "Made a vocal sing in Japanese");
});

test("voices: looking at them, and choosing one", () => {
  assert.equal(describeTool("list_voices", {}), "Looked at your voices");
  assert.equal(describeTool("set_voice", { track_id: "2", voice: "Teto" }), "Chose the voice “Teto”");
});

test("controller lanes by name, any other CC by number", () => {
  assert.equal(describeTool("set_lane", { lane: "cc1" }), "Drew a clip's mod wheel lane");
  assert.equal(describeTool("set_lane", { lane: "cc11" }), "Drew a clip's expression lane");
  assert.equal(describeTool("set_lane", { lane: "pitchBend" }), "Drew a clip's pitch bend lane");
  assert.equal(describeTool("set_lane", { lane: "cc2" }), "Drew a clip's CC 2 lane");
  assert.equal(describeTool("set_lane", {}), "Drew a clip's controller lane");
});

test("takes: playing one, and lines without a take number", () => {
  assert.equal(describeTool("choose_take", { take: 3 }), "Played take 3 of a clip");
  assert.equal(describeTool("choose_take", { action: "play" }), "Chose a take");
  assert.equal(describeTool("choose_take", { action: "delete" }), "Deleted a take");
});

test("volume and pan: missing values, and pan just off centre", () => {
  assert.equal(describeTool("set_volume", { track_id: "2" }), "Set a track's volume");
  assert.equal(describeTool("set_volume", { track_id: "master", db: 0 }), "Set the master volume to 0 dB");
  assert.equal(describeTool("set_pan", {}), "Panned a track");
  assert.equal(describeTool("set_pan", { pan: 0.004 }), "Panned a track to the centre");
  assert.equal(describeTool("set_pan", { pan: 1 }), "Panned a track 100% right");
});

test("sounds in words", () => {
  assert.equal(describeTool("add_track", { kind: "instrument", preset: "electric-piano" }), "Added an electric piano track");
  assert.equal(describeTool("set_sound", { track_id: "2", sound: "kit-boom" }), "Changed a track's sound to boom kit");
});

test("mute and solo, on and off", () => {
  assert.equal(describeTool("set_mute", { on: true }), "Muted a track");
  assert.equal(describeTool("set_mute", { on: false }), "Unmuted a track");
  assert.equal(describeTool("set_solo", { on: true }), "Soloed a track");
  assert.equal(describeTool("set_solo", {}), "Unsoloed a track");
});

test("effects by their names in Label, and sends to a bus", () => {
  assert.equal(describeTool("add_effect", { track_id: "2", effect: "eq" }), "Added EQ");
  assert.equal(describeTool("add_effect", { track_id: "2", effect: "pitch" }), "Added Pitch Shift");
  assert.equal(describeTool("add_effect", { track_id: "2", effect: "chorus" }), "Added Chorus");
  assert.equal(describeTool("add_effect", { track_id: "2", effect: "something new" }), "Added an effect");
  assert.equal(describeTool("set_effect_param", { param: "mix", value: 0.3 }), "Adjusted an effect");
  assert.equal(describeTool("set_effect_param", { param: "12", shown: "-12 dB" }), "Set an effect's control to -12 dB");
  assert.equal(describeTool("add_effect", { track_id: "2", plugin_id: "VST3-x" }), "Added one of your plugins");
  assert.equal(describeTool("remove_effect", {}), "Removed an effect");
  assert.equal(describeTool("add_send", { track_id: "2", bus_id: "9" }), "Sent a track to a bus");
  assert.equal(describeTool("set_output", { track_id: "2", bus_id: "9" }), "Made a track play into a bus");
  assert.equal(describeTool("set_output", { track_id: "2", bus_id: "master" }), "Made a track play into the master");
  assert.equal(describeTool("set_output", { track_id: "2" }), "Made a track play into a new bus");
});

test("measuring the song: the mix, each track, or what causes a problem", () => {
  assert.equal(describeTool("measure_sound", {}), "Measured how the mix sounds");
  assert.equal(describeTool("measure_sound", { what: "mix" }), "Measured how the mix sounds");
  assert.equal(describeTool("measure_sound", { what: "tracks", track_ids: ["2", "3"] }), "Measured how loud each track is");
  assert.equal(describeTool("measure_sound", { what: "causes" }), "Looked for the tracks behind a problem");
  assert.equal(describeTool("measure_sound", { what: "something new" }), "Measured how the mix sounds");
});

test("the user's own plugins: looking reads only, choosing one names no plugin", () => {
  assert.equal(describeTool("list_plugins", {}), "Looked at your plugins");
  assert.ok(readsOnly("list_plugins"));
  assert.equal(describeTool("set_sound", { track_id: "2", plugin_id: "VST3-x" }), "Changed a track's sound to one of your instruments");
  assert.equal(describeTool("set_sound", { track_id: "2", plugin_id: "VST3-x", sound: "kit-boom" }), "Changed a track's sound to one of your instruments");
  assert.equal(describeTool("add_effect", { track_id: "master", plugin_id: "CLAP-y" }), "Added one of your plugins");
  assert.ok(!readsOnly("set_sound") && !readsOnly("add_effect") && !readsOnly("set_effect_param"));
});

test("transport", () => {
  assert.equal(describeTool("play", {}), "Started playback");
  assert.equal(describeTool("stop", {}), "Stopped playback");
});
