// MIDI takes (arranging step 6c, daw/MidiTakes): loop-recording MIDI keeps each pass as a take of
// one clip, and MIDI already under the loop becomes the first take. The clip's take menu plays
// another take, deletes one or keeps only one, each one undo step. With "Each pass is a take" off
// (Audio Settings → MIDI), passes merge as before. Notes are played through midi.note, the path
// musical typing takes (no MIDI device needed). The user's settings are put back as found.
// Usage: node midi-takes-test.mjs   (app running with the DevTools port)
import { connect, sleep, shot } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const SECONDS_PER_BEAT = 0.5; // 120 BPM
// The notes that sound in a clip: inside its visible part (a trimmed clip keeps the rest, hidden).
const sounding = (c) => c.notes.filter((n) => n.start * SECONDS_PER_BEAT >= c.offset - 1e-6 && n.start * SECONDS_PER_BEAT < c.offset + c.length).map((n) => n.pitch);
const clips = (s) => s.tracks[0].clips.slice().sort((a, b) => a.start - b.start);
const describe = (s) => JSON.stringify(clips(s).map((c) => [c.start, c.length, c.offset, c.notes.map((n) => n.pitch), c.takes ?? null]));
const note = async (pitch, holdMs) => {
  await app.send({ type: "midi.note", note: pitch, velocity: 0.8 });
  await sleep(holdMs);
  await app.send({ type: "midi.note", note: pitch, velocity: 0 });
};

const user = await app.send({ type: "midi.settings" });
check("the setting is there, on by default or as the user left it", user.ok && typeof user.loopTakes === "boolean", JSON.stringify(user));
await app.send({ type: "midi.set", followSelection: true, recording: "merge", loopTakes: true });

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", index: 0, bpm: 120 });
await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
await sleep(400);
let s = await state();
const old = await app.send({ type: "clip.addMidi", trackId: s.tracks[0].id, start: 0, length: 4 });
await app.send({ type: "clip.setNotes", id: old.id, notes: [{ pitch: 48, start: 0, length: 1, velocity: 100 }, { pitch: 50, start: 5, length: 1, velocity: 100 }] });
await app.send({ type: "transport.setRange", start: 0, end: 2 });
await app.send({ type: "transport.setLoop", on: true });

// Three passes over 0-2 s: C4 in the first, E4 in the second, G4 in the third (stopped half-way).
// Each note is played about 0.7 s into its pass, well clear of the loop's ends.
const recordPasses = async (pitches) => {
  await app.send({ type: "transport.seek", time: 0 });
  await sleep(200);
  const rec = await app.send({ type: "transport.record" });
  const started = Date.now();
  for (const [i, pitch] of pitches.entries()) {
    await sleep(Math.max(0, started + i * 2000 + 700 - Date.now()));
    await note(pitch, 300);
  }
  await sleep(Math.max(0, started + (pitches.length - 1) * 2000 + 1500 - Date.now()));
  await app.send({ type: "transport.record" });
  await sleep(1200);
  return rec;
};

const rec = await recordPasses([60, 64, 67]);
check("loop recording starts", rec.ok && rec.recording, JSON.stringify(rec));
s = await state();
const take = clips(s).find((c) => c.takes);
check("one clip holds the passes as takes: the old notes, then three passes", take?.takes?.count === 4, describe(s));
check("the newest pass plays", take?.takes?.current === 3 && JSON.stringify(sounding(take)) === "[67]", describe(s));
check("the clip covers the loop", take && Math.abs(take.start) < 1e-3 && Math.abs(take.length - 2) < 1e-3, describe(s));
check("the old clip gave up the loop's stretch and keeps the rest (D3 at 2.5 s still sounds)",
  clips(s).some((c) => !c.takes && c.start >= 2 - 1e-3 && JSON.stringify(sounding(c)) === "[50]"), describe(s));
await shot(app, "midi-takes-clip");

const select = await app.send({ type: "clip.selectTake", id: take.id, take: 0 });
s = await state();
let now = clips(s).find((c) => c.id === take.id);
check("choosing take 1 plays what was there before (C3)", select.ok && now.takes.current === 0 && JSON.stringify(sounding(now)) === "[48]", describe(s));
await app.send({ type: "clip.selectTake", id: take.id, take: 1 });
now = clips(await state()).find((c) => c.id === take.id);
check("choosing take 2 plays the first pass (C4)", now.takes.current === 1 && JSON.stringify(sounding(now)) === "[60]");
await app.send({ type: "edit.undo" });
now = clips(await state()).find((c) => c.id === take.id);
check("undo goes back to take 1", now.takes.current === 0 && JSON.stringify(sounding(now)) === "[48]", JSON.stringify(now.takes));

check("a take that doesn't exist is refused", !(await app.send({ type: "clip.selectTake", id: take.id, take: 9 })).ok);
const del = await app.send({ type: "clip.deleteTake", id: take.id, take: 0 });
now = clips(await state()).find((c) => c.id === take.id);
check("deleting the playing take 1: three left, the next oldest (C4) plays", del.ok && now.takes.count === 3 && JSON.stringify(sounding(now)) === "[60]", JSON.stringify(now.takes));
const keep = await app.send({ type: "clip.keepTake", id: take.id });
now = clips(await state()).find((c) => c.id === take.id);
check("keep only this take: a plain clip playing C4", keep.ok && !now.takes && JSON.stringify(sounding(now)) === "[60]", JSON.stringify(now));
check("a plain clip has no takes to choose", !(await app.send({ type: "clip.selectTake", id: take.id, take: 0 })).ok);

for (let i = 0; i < 4; ++i) await app.send({ type: "edit.undo" }); // keep, delete, choose take 1, record
s = await state();
check("undoing the recording puts the old clip back whole", clips(s).length === 1 && JSON.stringify(sounding(clips(s)[0]).sort()) === "[48,50]" && !clips(s)[0].takes, describe(s));

// ---- Setting off: passes merge -------------------------------------------------------------------
const off = await app.send({ type: "midi.set", loopTakes: false });
check("the setting turns off", off.ok && off.loopTakes === false, JSON.stringify(off));
await recordPasses([60, 64]);
s = await state();
check("setting off: no takes, each pass merges into the clip", !clips(s).some((c) => c.takes) &&
  [48, 60, 64].every((p) => clips(s).some((c) => sounding(c).includes(p))), describe(s));

await app.send({ type: "midi.set", followSelection: user.followSelection, recording: user.recording, loopTakes: user.loopTakes });
await app.send({ type: "project.new", discardChanges: true });
app.close();
