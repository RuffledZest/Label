// Playing a vocal track live (daw/MidiInput, vocal/core/LiveTone): a selected vocal track takes
// MIDI like an instrument track. Notes played on it sound as a soft stand-in tone (the voice can't
// sing a note before it's rendered); Record writes them as notes, and the voice sings them.
// Notes are played through midi.note, the path musical typing takes (no MIDI device needed).
// Usage: node vocal-live-test.mjs   (app running with the DevTools port; test voicebank in .work/voice)
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const voice = path.join(here, ".work", "voice", "Label Test Voice");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 8000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};
const vocalTrack = (s) => s.tracks.find((t) => t.kind === "vocal");

const user = await app.send({ type: "midi.settings" });
await app.send({ type: "midi.set", followSelection: true, recording: "merge" });
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", index: 0, bpm: 120 });
const added = await app.send({ type: "track.add", kind: "vocal" });
await app.send({ type: "vocal.setVoice", trackId: added.id, path: voice });
check("a new vocal track is current and plays MIDI", await waitFor(async () => vocalTrack(await state())?.live === true),
  JSON.stringify(vocalTrack(await state())?.live));
check("it has an arm button", await waitFor(async () => (await app.evaluate(`!!document.querySelector('.track-header[data-kind="vocal"] .toggle-arm')`)) === true, 3000));

// ---- The stand-in tone -------------------------------------------------------------------------
// Track levels arrive with the transport's ticks while it plays; the track has no clips, so all it
// can play is the live tone.
await app.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
const levelNow = async () => {
  const ticks = JSON.parse(await app.evaluate(`JSON.stringify(window.__ticks.splice(0))`));
  return Math.max(-100, ...ticks.map((t) => Math.max(...(t.levels?.[added.id] ?? [-100]))));
};
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "transport.play" });
await sleep(800);
const quiet = await levelNow();
await app.send({ type: "midi.note", note: 60, velocity: 0.9 });
await sleep(800);
const toned = await levelNow();
await app.send({ type: "midi.note", note: 60, velocity: 0 });
await sleep(600);
await levelNow();
await sleep(500);
const after = await levelNow();
await app.send({ type: "transport.stop" });
check("silent before a note", quiet < -60, `${quiet.toFixed(1)} dB`);
check("a held note sounds (the stand-in tone)", toned > -40, `${toned.toFixed(1)} dB`);
check("and stops when it's let go", after < -60, `${after.toFixed(1)} dB`);

// ---- Recorded notes sing -----------------------------------------------------------------------
await app.send({ type: "transport.seek", time: 0 });
await sleep(200);
const rec = await app.send({ type: "transport.record" });
check("Record with nothing armed records the vocal track", rec.ok && rec.recording, JSON.stringify(rec));
await sleep(600);
for (const pitch of [60, 62, 64]) {
  await app.send({ type: "midi.note", note: pitch, velocity: 0.8 });
  await sleep(350);
  await app.send({ type: "midi.note", note: pitch, velocity: 0 });
  await sleep(150);
}
await sleep(300);
await app.send({ type: "transport.record" });
check("the notes land in a clip on the vocal track", await waitFor(async () => vocalTrack(await state())?.clips.length === 1, 10000),
  JSON.stringify(vocalTrack(await state())?.clips.map((c) => c.kind)));
let s = await state();
const notes = [...(vocalTrack(s)?.clips[0]?.notes ?? [])].sort((a, b) => a.start - b.start);
check("C D E, in order", JSON.stringify(notes.map((n) => n.pitch)) === "[60,62,64]", JSON.stringify(notes.map((n) => [n.pitch, n.lyric])));
check("the voice sings them (every phrase renders)", await waitFor(async () => {
  const v = vocalTrack(await state())?.vocal;
  return v && v.phrases > 0 && v.rendered === v.phrases;
}, 30000), JSON.stringify(vocalTrack(await state())?.vocal && { phrases: vocalTrack(await state()).vocal.phrases, rendered: vocalTrack(await state()).vocal.rendered }));
s = await state();
check("one undo step", s.undoName === "Record", s.undoName);

// ---- Capture works on vocal tracks too ---------------------------------------------------------
await app.send({ type: "edit.undo" });
await app.send({ type: "transport.seek", time: 2 });
await sleep(200);
await app.send({ type: "midi.note", note: 67, velocity: 0.8 });
await sleep(300);
await app.send({ type: "midi.note", note: 67, velocity: 0 });
await sleep(200);
const captured = await app.send({ type: "midi.capture" });
check("Capture MIDI on a vocal track", captured.ok && JSON.stringify(vocalTrack(await state())?.clips[0]?.notes.map((n) => n.pitch)) === "[67]", JSON.stringify(captured));

await app.send({ type: "midi.set", followSelection: user.followSelection, recording: user.recording });
await app.send({ type: "project.new", discardChanges: true });
app.close();
