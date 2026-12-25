// Quantize on input (daw/MidiInput::setQuantise, Settings → MIDI → Quantize): with a grid
// chosen, recorded notes and captured notes start on it; "off" (the default) keeps the timing as
// played. Notes are played through midi.note, the path musical typing takes, at times that aren't
// on any grid. The user's settings are put back as found.
// Usage: node midi-quantise-test.mjs   (app running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 8000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};
const SECONDS_PER_BEAT = 0.5; // 120 BPM
/** Each note's start in song beats. */
const startsOf = (s) => s.tracks[0].clips.flatMap((c) => c.notes.map((n) => c.start / SECONDS_PER_BEAT + n.start)).sort((a, b) => a - b);
const onGrid = (beats, step) => beats.every((b) => Math.abs(b / step - Math.round(b / step)) < 0.01);
const note = async (pitch, holdMs) => {
  await app.send({ type: "midi.note", note: pitch, velocity: 0.8 });
  await sleep(holdMs);
  await app.send({ type: "midi.note", note: pitch, velocity: 0 });
};

const user = await app.send({ type: "midi.settings" });
check("the setting is there", user.ok && typeof user.quantise === "string", JSON.stringify(user));
await app.send({ type: "midi.set", followSelection: true, recording: "merge", quantise: "off" });
check("a wrong grid is refused", !(await app.send({ type: "midi.set", quantise: "1/5" })).ok);

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", index: 0, bpm: 120 });
await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
check("an instrument track plays MIDI", await waitFor(async () => (await state()).tracks[0]?.live === true));

const record = async () => {
  await app.send({ type: "transport.seek", time: 0 });
  await sleep(200);
  await app.send({ type: "transport.record" });
  await sleep(730);           // off the beat on purpose
  await note(60, 190);
  await sleep(170);
  await note(62, 210);
  await sleep(330);
  await note(64, 170);
  await sleep(400);
  await app.send({ type: "transport.record" });
  await waitFor(async () => (await state()).tracks[0]?.clips.some((c) => c.notes.length === 3), 8000);
  return state();
};

// ---- Off: as played ----------------------------------------------------------------------------
let s = await record();
let starts = startsOf(s);
check("off: three notes recorded", starts.length === 3, JSON.stringify(starts));
check("off: they keep the played timing (not all on 1/8 notes)", !onGrid(starts, 0.5), JSON.stringify(starts.map((b) => b.toFixed(3))));
await app.send({ type: "edit.undo" });

// ---- 1/8 notes: recording ----------------------------------------------------------------------
const set = await app.send({ type: "midi.set", quantise: "1/8" });
check("the grid changes to 1/8 notes", set.ok && set.quantise === "1/8", JSON.stringify(set));
s = await record();
starts = startsOf(s);
check("1/8: three notes recorded", starts.length === 3, JSON.stringify(starts));
check("1/8: each starts on an eighth note", onGrid(starts, 0.5), JSON.stringify(starts.map((b) => b.toFixed(3))));
await app.send({ type: "edit.undo" });

// ---- 1/4 notes: capture ------------------------------------------------------------------------
await app.send({ type: "midi.set", quantise: "1/4" });
await app.send({ type: "transport.seek", time: 1.13 });   // a playhead off the beat
await sleep(200);
await note(67, 200);
await sleep(380);
await note(69, 200);
await sleep(200);
const captured = await app.send({ type: "midi.capture" });
starts = startsOf(await state());
check("1/4: a capture starts its notes on beats too", captured.ok && starts.length === 2 && onGrid(starts, 1), JSON.stringify(starts.map((b) => b.toFixed(3))));

// ---- Key touch: how hard a keyboard's keys must be played (Settings, MIDI) --------------------------
const touch = await app.send({ type: "midi.set", touch: "fixed", fixedVelocity: 90 });
check("key touch can be one velocity for every note", touch.ok && touch.touch === "fixed" && touch.fixedVelocity === 90, JSON.stringify(touch));
check("a wrong touch or velocity is refused", !(await app.send({ type: "midi.set", touch: "feather" })).ok && !(await app.send({ type: "midi.set", fixedVelocity: 200 })).ok);
await app.evaluate(`document.querySelector('.status-midi').click()`); // opens Settings on MIDI
check("Settings shows it with its velocity", await waitFor(async () => (await app.evaluate(`JSON.stringify([document.querySelector("#midi-touch")?.value, document.querySelector(".settings-touch input")?.value])`)) === '["fixed","90"]'));
await shot(app, "key-touch");
await app.evaluate(`document.querySelector("dialog[open]")?.close()`);
await app.send({ type: "midi.set", touch: user.touch, fixedVelocity: user.fixedVelocity });

await app.send({ type: "midi.set", followSelection: user.followSelection, recording: user.recording, quantise: user.quantise });
await app.send({ type: "project.new", discardChanges: true });
app.close();
