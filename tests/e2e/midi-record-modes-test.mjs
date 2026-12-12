// Recording MIDI over a MIDI clip (daw/MidiInput::setRecordingMode, Audio Settings → MIDI → "Over
// a clip"): "merge" (the default) adds what's played to the clip's notes, "replace" clears the
// recorded stretch first. Notes are played through midi.note, the path musical typing takes (no
// MIDI device needed). The user's settings are put back as found.
// Usage: node midi-record-modes-test.mjs   (app running with the DevTools port)
import { connect, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const SECONDS_PER_BEAT = 0.5; // 120 BPM
// The notes that sound: inside each clip's visible part (a trimmed clip keeps the rest, hidden).
const pitches = (s) => s.tracks[0].clips
  .flatMap((c) => c.notes.filter((n) => n.start * SECONDS_PER_BEAT >= c.offset - 1e-6 && n.start * SECONDS_PER_BEAT < c.offset + c.length).map((n) => n.pitch))
  .sort((a, b) => a - b);
const note = async (pitch, holdMs) => {
  await app.send({ type: "midi.note", note: pitch, velocity: 0.8 });
  await sleep(holdMs);
  await app.send({ type: "midi.note", note: pitch, velocity: 0 });
};

const user = await app.send({ type: "midi.settings" });
check("the setting is there, merge by default or as the user left it", user.ok && ["merge", "replace"].includes(user.recording), JSON.stringify(user));
await app.send({ type: "midi.set", followSelection: true, recording: "merge" });

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", index: 0, bpm: 120 });
await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
await sleep(400);
let s = await state();
const clip = await app.send({ type: "clip.addMidi", trackId: s.tracks[0].id, start: 0, length: 4 });
await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 48, start: 0, length: 1, velocity: 100 }] });
check("a MIDI clip with one note (C3 at the start)", JSON.stringify(pitches(await state())) === "[48]");

const recordOver = async () => {
  await app.send({ type: "transport.seek", time: 0 });
  await sleep(200);
  const rec = await app.send({ type: "transport.record" });
  await sleep(700);
  await note(60, 300);
  await sleep(500);
  await app.send({ type: "transport.record" });
  await sleep(1200);
  return rec;
};

// ---- Merge -------------------------------------------------------------------------------------
const merged = await recordOver();
check("recording over it starts", merged.ok && merged.recording, JSON.stringify(merged));
s = await state();
check("merge: the played note joins the clip's notes", JSON.stringify(pitches(s)) === "[48,60]", JSON.stringify(s.tracks[0].clips.map((c) => [c.name, c.notes.map((n) => n.pitch)])));
check("merge: in the same clip", s.tracks[0].clips.length === 1, String(s.tracks[0].clips.length));
await app.send({ type: "edit.undo" });
check("undo puts the clip back as it was", JSON.stringify(pitches(await state())) === "[48]");

// ---- Replace -----------------------------------------------------------------------------------
const set = await app.send({ type: "midi.set", recording: "replace" });
check("the setting changes to replace", set.ok && set.recording === "replace", JSON.stringify(set));
check("a wrong value is refused", !(await app.send({ type: "midi.set", recording: "both" })).ok);
await recordOver();
s = await state();
check("replace: only the played note sounds (C3 is cleared from the recorded stretch)", JSON.stringify(pitches(s)) === "[60]",
  JSON.stringify(s.tracks[0].clips.map((c) => [c.name, c.start, c.length, c.offset, c.notes.map((n) => [n.pitch, n.start])])));
check("replace: the rest of the old clip stays after the recording", s.tracks[0].clips.some((c) => c.start > 1 && c.start + c.length >= 4 - 1e-3),
  JSON.stringify(s.tracks[0].clips.map((c) => [c.start, c.length])));

await app.send({ type: "midi.set", followSelection: user.followSelection, recording: user.recording });
await app.send({ type: "project.new", discardChanges: true });
app.close();
