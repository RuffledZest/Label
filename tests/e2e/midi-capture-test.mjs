// Capture MIDI (daw/MidiCapture, Edit → Capture MIDI, Shift+R): what was played on the MIDI input
// without recording becomes a MIDI clip on the selected instrument track. Played while stopped, the
// notes land from the playhead on, spaced as played; played along with the song, where the song
// was. One undo step; a second capture doesn't repeat the first; recording clears what came before.
// Notes are played through midi.note, the path musical typing takes (no MIDI device needed).
// Usage: node midi-capture-test.mjs   (app running with the DevTools port)
import { connect, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 8000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};
const note = async (pitch, holdMs, velocity = 0.8) => {
  await app.send({ type: "midi.note", note: pitch, velocity });
  await sleep(holdMs);
  await app.send({ type: "midi.note", note: pitch, velocity: 0 });
};
const SECONDS_PER_BEAT = 0.5; // 120 BPM
const notesOf = (clip) => clip?.notes.map((n) => ({ pitch: n.pitch, at: clip.start + n.start * SECONDS_PER_BEAT, length: n.length * SECONDS_PER_BEAT, velocity: n.velocity })) ?? [];
const near = (a, b, tolerance) => Math.abs(a - b) <= tolerance;

const userSetting = (await app.send({ type: "midi.settings" })).followSelection;
await app.send({ type: "midi.set", followSelection: true });
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", index: 0, bpm: 120 });
await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
check("a new instrument track plays MIDI", await waitFor(async () => (await state()).tracks[0]?.live === true));

// ---- Nothing yet -------------------------------------------------------------------------------
const none = await app.send({ type: "midi.capture" });
check("nothing played: nothing to capture, and it says so", !none.ok && none.code === "nothingPlayed", JSON.stringify(none));

// ---- Played while stopped ----------------------------------------------------------------------
await app.send({ type: "transport.seek", time: 4 });
await sleep(300);
await note(60, 300);
await sleep(500);
await note(64, 300, 0.5);
await sleep(300);
// Shift+R, as a user would (the UI selects the new clip).
await app.evaluate("document.activeElement?.blur()");
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "R", code: "KeyR", windowsVirtualKeyCode: 82, modifiers: 8 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "R", code: "KeyR", windowsVirtualKeyCode: 82, modifiers: 8 });
check("Shift+R after playing while stopped makes a clip", await waitFor(async () => (await state()).tracks[0]?.clips.length === 1));
let s = await state();
let clip = s.tracks[0]?.clips[0];
let notes = notesOf(clip);
check("a MIDI clip named after its track", clip?.kind === "midi" && clip.name === s.tracks[0].name, `${clip?.kind} ${clip?.name}`);
check("the notes in the order played", JSON.stringify(notes.map((n) => n.pitch)) === "[60,64]", JSON.stringify(notes));
check("the first at the playhead (4 s)", near(notes[0]?.at ?? -1, 4, 0.02), JSON.stringify(notes[0]));
check("the second as far after it as it was played (~0.8 s)", near((notes[1]?.at ?? 0) - (notes[0]?.at ?? 0), 0.8, 0.25), JSON.stringify(notes));
check("held as long as played (~0.3 s)", near(notes[0]?.length ?? 0, 0.3, 0.15), JSON.stringify(notes.map((n) => n.length)));
check("at the played velocities (0.8 and 0.5 of full)", near(notes[0]?.velocity ?? 0, 102, 2) && near(notes[1]?.velocity ?? 0, 64, 2), JSON.stringify(notes.map((n) => n.velocity)));
check("the new clip is selected", await waitFor(async () => (await app.evaluate(`document.querySelectorAll('[data-selected="true"]').length`)) === 1, 3000));
check("one undo step", s.undoName === "Capture MIDI", s.undoName);

const again = await app.send({ type: "midi.capture" });
check("a second capture doesn't repeat the first", !again.ok && again.code === "nothingPlayed", JSON.stringify(again));
await app.send({ type: "edit.undo" });
check("undo takes the clip away", (await state()).tracks[0]?.clips.length === 0);

// ---- Played along with the song ----------------------------------------------------------------
await app.send({ type: "transport.seek", time: 0 });
await sleep(200);
await app.send({ type: "transport.play" });
const startedAt = Date.now();
await sleep(1500);
const playedAt = (Date.now() - startedAt) / 1000;
await note(67, 400);
await sleep(600);
await app.send({ type: "transport.stop" });
await sleep(300);
const rolling = await app.send({ type: "midi.capture" });
check("Capture MIDI after playing along makes a clip", rolling.ok && rolling.notes === 1, JSON.stringify(rolling));
notes = notesOf((await state()).tracks[0]?.clips[0]);
check("the note where the song was when it was played (~1.5 s)", near(notes[0]?.at ?? -1, playedAt, 0.3), `${JSON.stringify(notes)} played at ${playedAt}`);

// ---- Over a clip, with the pedal ---------------------------------------------------------------
const overAClip = (await app.send({ type: "midi.settings" })).recording;
await app.send({ type: "midi.set", recording: "merge" });
const before = (await state()).tracks[0].clips[0];
await app.send({ type: "transport.seek", time: before.start });
await sleep(300);
await app.send({ type: "midi.controller", controller: 64, value: 127 });
await note(72, 200);
await app.send({ type: "midi.controller", controller: 64, value: 0 });
await sleep(200);
const into = await app.send({ type: "midi.capture" });
let clips = (await state()).tracks[0].clips;
check("captured over a clip, the notes go into it", into.ok && clips.length === 1 && clips[0].id === before.id && clips[0].notes.length === before.notes.length + 1, JSON.stringify({ into, clips: clips.length, notes: clips[0]?.notes.length }));
const pedal = clips[0]?.controllers?.cc64 ?? [];
check("the sustain pedal came along: down, then up", pedal.length === 4 && pedal[1] === 127 && pedal[3] === 0, JSON.stringify(clips[0]?.controllers));

await app.send({ type: "midi.set", recording: "replace" });
await app.send({ type: "transport.seek", time: before.start });
await sleep(300);
await note(76, 200);
await sleep(200);
const instead = await app.send({ type: "midi.capture" });
clips = (await state()).tracks[0].clips;
check("with Over a clip on Replace, it takes the place of what was there", instead.ok && clips.some((c) => c.id === instead.ids[0] && c.notes.length === 1 && c.notes[0].pitch === 76)
  && !clips.some((c) => c.id !== instead.ids[0] && c.start < before.start + 0.4 && c.start + c.length > before.start + 0.05), JSON.stringify(clips.map((c) => [c.start, c.length, c.notes.length])));
await app.send({ type: "midi.set", recording: overAClip });

// ---- Recording clears what came before ---------------------------------------------------------
await app.send({ type: "edit.undo" });
await note(72, 200);
await sleep(200);
const rec = await app.send({ type: "transport.record" });
check("recording starts (the selected track, nothing armed)", rec.ok && rec.recording, JSON.stringify(rec));
await sleep(500);
await app.send({ type: "transport.record" });
// A take takes a moment to finish, longer on a busy PC: until then Label answers that it's recording.
let afterRecording;
await waitFor(async () => !/recording/i.test((afterRecording = await app.send({ type: "midi.capture" })).error ?? ""), 15000);
check("after a recording, what was played before it isn't captured", !afterRecording.ok && afterRecording.code === "nothingPlayed", JSON.stringify(afterRecording));

// ---- No track to capture into ------------------------------------------------------------------
await app.send({ type: "midi.set", followSelection: false });
await note(60, 200);
const noTrack = await app.send({ type: "midi.capture" });
check("with no instrument track playing MIDI it says where to go", !noTrack.ok && noTrack.code === "noTrack", JSON.stringify(noTrack));

await app.send({ type: "midi.set", followSelection: userSetting });
await app.send({ type: "project.new", discardChanges: true });
app.close();
