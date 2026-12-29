// The AI assistant's tools against the real Label (docs/plan-ai.md step 1): a turn of tool calls
// builds a short song, everything lands where it should (in beats), the turn is ONE undo step
// ("AI: ..."), undo takes it all back and redo brings it back, the user's own tracks aren't
// deleted without their OK, and bad calls are refused with a reason.
// Usage: node ai-tools-test.mjs   (app running with the DevTools port; run-all.mjs does it)
import { connect } from "./cdp.mjs";

const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const app = await connect();
const state = async () => (await app.send({ type: "project.state" })).state;

await app.send({ type: "project.new", discardChanges: true });
const before = await state();

const listed = await app.send({ type: "ai.tools" });
const names = (listed.tools ?? []).map((t) => t.name);
check("Label lists its tools for an AI", listed.ok && names.includes("get_song") && names.includes("set_notes") && names.length >= 20,
  `${names.length} tools`);
check("every tool has an object schema", (listed.tools ?? []).every((t) => t.input_schema?.type === "object" && t.description));

// One turn, as an agent makes it: each call may use the ids the calls before it returned.
const call = async (name, args = {}) => (await app.send({ type: "ai.call", name, args })).result;
check("a turn opens", (await app.send({ type: "ai.beginTurn", turn: "make a short song" })).ok);
check("only one at a time", !(await app.send({ type: "ai.beginTurn", turn: "another" })).ok);

const results = [];
results.push(await call("set_tempo", { bpm: 90 }));
const bass = await call("add_track", { kind: "instrument", preset: "bass", name: "AI Bass" });
results.push(bass);
const bassClip = await call("add_midi_clip", { track_id: bass.track_id, start_beat: 4, length_beats: 8 });
results.push(bassClip);
results.push(await call("set_notes", { clip_id: bassClip.clip_id, notes: [
  { pitch: 40, start: 0, length: 2 }, { pitch: 43, start: 2, length: 2 }, { pitch: 45, start: 4, length: 2 }, { pitch: 47, start: 6, length: 4 } ] }));
const vocal = await call("add_track", { kind: "vocal", name: "AI Vocal" });
results.push(vocal);
const vocalClip = await call("add_midi_clip", { track_id: vocal.track_id, start_beat: 4, length_beats: 4 });
results.push(vocalClip);
results.push(await call("set_notes", { clip_id: vocalClip.clip_id, notes: [
  { pitch: 69, start: 0, length: 1, lyric: "ra" }, { pitch: 71, start: 1, length: 1, lyric: "ra" }, { pitch: 72, start: 2, length: 2, lyric: "ra" } ] }));
results.push(await call("set_lane", { clip_id: bassClip.clip_id, lane: "cc1", points: [[0, 0], [2, 64], [4, 127]] }));
results.push(await call("set_volume", { track_id: bass.track_id, db: -6 }));
results.push(await call("set_sound", { track_id: bass.track_id, sound: "acid-bass" }));
results.push(await call("add_effect", { track_id: bass.track_id, effect: "arpeggiator" }));
const reverb = await call("add_effect", { track_id: vocal.track_id, effect: "reverb" });
results.push(reverb);
const failed = results.filter((r) => !r?.ok);
check("every call in the turn works", failed.length === 0, JSON.stringify(failed));
check("the turn closes", (await app.send({ type: "ai.endTurn" })).ok);

// What the song looks like now.
let s = await state();
const byName = (n) => s.tracks.find((t) => t.name === n);
const secondsPerBeat = 60 / 90;
check("the tempo is set", Math.abs(s.bpm - 90) < 1e-6, String(s.bpm));
const b = byName("AI Bass"), v = byName("AI Vocal");
check("the tracks are there, named", !!b && !!v && b.kind === "instrument" && v.kind === "vocal", s.tracks.map((t) => `${t.name}/${t.kind}`).join(", "));
check("the bass has its new sound, with the arpeggiator before it", b?.plugins.map((p) => p.type ?? p.name).join().includes("rpeggiator") && b.plugins.length === 2, JSON.stringify(b?.plugins.map((p) => [p.type, p.name])));
const bc = b?.clips[0];
check("the clip starts on beat 4 and holds its notes (it grew to fit them)",
  bc && Math.abs(bc.start - 4 * secondsPerBeat) < 1e-3 && bc.notes.length === 4 && Math.abs(bc.length - 10 * secondsPerBeat) < 1e-3,
  bc ? `start ${bc.start.toFixed(3)} s, length ${bc.length.toFixed(3)} s, ${bc.notes.length} notes` : "no clip");
check("set_lane draws the bass's mod wheel", JSON.stringify(bc?.controllers?.cc1) === JSON.stringify([0, 0, 2, 64, 4, 127]), JSON.stringify(bc?.controllers));
check("the vocal notes have their lyrics", v?.clips[0]?.notes.map((n) => n.lyric).join(" ") === "ra ra ra", JSON.stringify(v?.clips[0]?.notes.map((n) => n.lyric)));
check("the mix and the effect are set", Math.abs(b?.volumeDb + 6) < 0.01 && v?.plugins.some((p) => p.id === reverb.effect_id), `bass ${b?.volumeDb} dB`);

const song = await app.send({ type: "ai.run", calls: [{ name: "get_song", args: {} }] });
const summary = song.results?.[0];
check("get_song shows it in beats", summary?.ok && summary.tracks.some((t) => t.name === "AI Bass" && t.clips[0]?.start_beat === 4 && t.clips[0]?.length_beats === 10),
  JSON.stringify(summary?.tracks?.map((t) => t.clips?.[0])));

// One undo step for the whole turn.
check("the whole turn is one undo step, named for it", s.undoName === "AI: make a short song", s.undoName);
await app.send({ type: "edit.undo" });
s = await state();
check("one undo takes all of it back", s.tracks.length === before.tracks.length && Math.abs(s.bpm - before.bpm) < 1e-6,
  `${s.tracks.length} tracks, ${s.bpm} BPM`);
await app.send({ type: "edit.redo" });
s = await state();
check("and redo brings it back", !!byName("AI Bass") && !!byName("AI Vocal") && Math.abs(s.bpm - 90) < 1e-6);

// The user's own track: not deleted without their OK.
const mine = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const refused = await app.send({ type: "ai.run", turn: "tidy up", calls: [{ name: "delete_track", args: { track_id: mine.id } }] });
s = await state();
check("deleting the user's track asks first", refused.results?.[0]?.ok === false && refused.results[0].needsConfirmation && s.tracks.some((t) => t.id === mine.id),
  JSON.stringify(refused.results?.[0]));
const agreed = await app.send({ type: "ai.run", turn: "tidy up", confirmDeletes: true, calls: [{ name: "delete_track", args: { track_id: mine.id } }] });
s = await state();
check("with the user's OK it goes", agreed.results?.[0]?.ok && !s.tracks.some((t) => t.id === mine.id));

// Refused with a reason, nothing changed.
const undoBefore = s.undoName;
const bad = await app.send({ type: "ai.run", turn: "bad", calls: [
  { name: "set_tempo", args: { bpm: 9000 } }, { name: "delete_everything", args: {} }, { name: "set_volume", args: { track_id: "nope", db: 0 } }] });
check("bad calls are refused with reasons", bad.results?.every((r) => r.ok === false && r.error), JSON.stringify(bad.results?.map((r) => r.error)));
s = await state();
check("and a turn that changed nothing adds no undo step", s.undoName === undoBefore, `${s.undoName} vs ${undoBefore}`);
check("a call outside a turn is refused", !(await app.send({ type: "ai.call", name: "get_song", args: {} })).ok);

// The tempo map (Vocal Pro step 6): a change at a bar, and positions after it in the song's beats.
await app.send({ type: "project.new", discardChanges: true });
const mapTurn = await app.send({ type: "ai.run", turn: "slow down from bar 3", calls: [
  { name: "set_tempo", args: { bpm: 120 } },
  { name: "set_tempo", args: { bpm: 60, from_bar: 3 } },
  { name: "add_track", args: { kind: "instrument", preset: "keys", name: "AI Keys" } }] });
check("a tempo change at a bar", mapTurn.results?.every((r) => r.ok), JSON.stringify(mapTurn.results));
s = await state();
check("the song's tempo map has it (bar 3 = beat 8)", s.tempos?.length === 2 && Math.abs(s.tempos[1].beat - 8) < 1e-6 && Math.abs(s.tempos[1].bpm - 60) < 1e-6,
  JSON.stringify(s.tempos));
const keys = s.tracks.find((t) => t.name === "AI Keys");
const placed = await app.send({ type: "ai.run", turn: "keys after the change", calls: [
  { name: "add_midi_clip", args: { track_id: keys?.id, start_beat: 10, length_beats: 2 } }, { name: "get_song", args: {} }] });
s = await state();
const kc = s.tracks.find((t) => t.name === "AI Keys")?.clips[0];
// Beat 8 is at 4 s (120 BPM); two beats at 60 BPM later is 6 s, and two beats last 2 s.
check("a clip after the change lands on its beat", kc && Math.abs(kc.start - 6) < 1e-3 && Math.abs(kc.length - 2) < 1e-3,
  kc ? `start ${kc.start.toFixed(3)} s, length ${kc.length.toFixed(3)} s` : "no clip");
const listedClip = placed.results?.[1]?.tracks?.find((t) => t.name === "AI Keys")?.clips?.[0];
check("get_song gives it back in beats, with the change listed by bar",
  listedClip?.start_beat === 10 && listedClip?.length_beats === 2 && placed.results?.[1]?.tempo_changes?.[0]?.bar === 3,
  JSON.stringify({ listedClip, changes: placed.results?.[1]?.tempo_changes }));
const eased = await app.send({ type: "ai.run", turn: "slow down gradually", calls: [{ name: "set_tempo", args: { bpm: 120, glide_to_next: true } }, { name: "get_song", args: {} }] });
s = await state();
check("set_tempo can glide to the next change", eased.results?.every((r) => r.ok) && s.tempos[0].ramp === true && eased.results[1].tempo_changes?.[0]?.glides_to_next === true && eased.results[1].tempo_changes.length === 2,
  JSON.stringify(eased.results?.[1]?.tempo_changes));
const removed = await app.send({ type: "ai.run", turn: "steady tempo", calls: [{ name: "remove_tempo_change", args: { at_bar: 3 } }] });
s = await state();
check("remove_tempo_change takes it away", removed.results?.[0]?.ok && s.tempos?.length === 1, JSON.stringify(s.tempos));

// Folders and track order (arranging step 4): the AI groups tracks, moves one out, colours one.
await app.send({ type: "project.new", discardChanges: true });
const drumsA = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const drumsB = await app.send({ type: "track.add", kind: "instrument", preset: "bass" });
const lead = await app.send({ type: "track.add", kind: "instrument", preset: "lead" });
const grouped = await app.send({ type: "ai.run", turn: "group the rhythm section", calls: [
  { name: "add_folder", args: { name: "Rhythm", track_ids: [drumsA.id, drumsB.id] } }] });
const folderId = grouped.results?.[0]?.folder_id;
s = await state();
const folder = s.tracks.find((t) => t.id === folderId);
check("add_folder makes a named folder holding the tracks", grouped.results?.[0]?.ok && folder?.kind === "folder" && folder.name === "Rhythm"
  && s.tracks.filter((t) => t.parent === folderId).length === 2, JSON.stringify(s.tracks.map((t) => [t.name, t.kind, t.parent ?? ""])));
const tidied = await app.send({ type: "ai.run", turn: "lead in, bass out, colour", calls: [
  { name: "move_track", args: { track_id: lead.id, into_folder_id: folderId } },
  { name: "move_track", args: { track_id: drumsB.id } },
  { name: "set_track_colour", args: { track_id: folderId, colour: "#e0457b" } }] });
s = await state();
const order = s.tracks.map((t) => t.id);
check("move_track puts a track into a folder and one out to the end", tidied.results?.every((r) => r.ok)
  && s.tracks.find((t) => t.id === lead.id)?.parent === folderId && !s.tracks.find((t) => t.id === drumsB.id)?.parent
  && order[order.length - 1] === drumsB.id, JSON.stringify(tidied.results));
check("set_track_colour colours the folder", s.tracks.find((t) => t.id === folderId)?.colour?.toLowerCase() === "#e0457b",
  s.tracks.find((t) => t.id === folderId)?.colour);
check("…in one undo step for the turn", s.undoName === "AI: lead in, bass out, colour", s.undoName);
await app.send({ type: "edit.undo" });
s = await state();
check("…and one undo takes back both moves and the colour", !s.tracks.find((t) => t.id === lead.id)?.parent
  && s.tracks.find((t) => t.id === drumsB.id)?.parent === folderId && s.tracks.find((t) => t.id === folderId)?.colour?.toLowerCase() !== "#e0457b",
  JSON.stringify(s.tracks.map((t) => [t.name, t.parent ?? "", t.colour])));
await app.send({ type: "edit.redo" });
s = await state();
check("…redo puts them back", s.tracks.find((t) => t.id === lead.id)?.parent === folderId && !s.tracks.find((t) => t.id === drumsB.id)?.parent);
const beforeUnpack = s.tracks.map((t) => t.id).filter((id) => id !== folderId);
// A folder from an earlier turn is the user's now: unpacking it asks, as a delete does.
const asked = await app.send({ type: "ai.run", turn: "no folders", calls: [{ name: "unpack_folder", args: { folder_id: folderId } }] });
s = await state();
check("unpacking a folder from an earlier turn asks first", asked.results?.[0]?.ok === false && asked.results[0].needsConfirmation
  && s.tracks.some((t) => t.id === folderId), JSON.stringify(asked.results));
const unpacked = await app.send({ type: "ai.run", turn: "no folders", confirmDeletes: true, calls: [{ name: "unpack_folder", args: { folder_id: folderId } }] });
s = await state();
check("…and with the user's OK the folder goes and its tracks stay", unpacked.results?.[0]?.ok && !s.tracks.some((t) => t.kind === "folder")
  && [drumsA.id, drumsB.id, lead.id].every((id) => s.tracks.some((t) => t.id === id)), JSON.stringify(unpacked.results));
check("…in the order they had, where the folder was", JSON.stringify(s.tracks.map((t) => t.id)) === JSON.stringify(beforeUnpack),
  JSON.stringify(s.tracks.map((t) => t.name)));


// Measuring: Label renders the song and the AI gets figures it can mix by. Drums and koto, whose
// renders are the same every time (the synth starts its waves anywhere: up to about 1 dB either way).
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "ai.beginTurn", turn: "two parts" });
const low = await call("add_track", { kind: "instrument", preset: "drums", name: "Low" });
const high = await call("add_track", { kind: "instrument", preset: "koto", name: "High" });
for (const [track, pitch] of [[low, 36], [high, 84]]) {
  const clip = await call("add_midi_clip", { track_id: track.track_id, start_beat: 0, length_beats: 16 });
  await call("set_notes", { clip_id: clip.clip_id, notes: [0, 2, 4, 6, 8, 10, 12, 14].map((start) => ({ pitch, start, length: 1.8 })) });
}
await call("add_send", { track_id: high.track_id });
await app.send({ type: "ai.endTurn" });
const undoWas = (await state()).undoName;

await app.send({ type: "ai.beginTurn", turn: "how does it sound" });
const mixed = await call("measure_sound");
check("measure_sound gives the mix's loudness, tone and stereo", mixed?.ok && mixed.mix.lufs < 0 && mixed.mix.lufs > -60 && mixed.mix.true_peak_db < 12
  && Object.keys(mixed.mix.tone_db).length === 8 && typeof mixed.mix.stereo.width === "number", JSON.stringify(mixed));
const each = await call("measure_sound", { what: "tracks" });
const lowOne = each?.tracks?.find((t) => t.track_id === low.track_id), highOne = each?.tracks?.find((t) => t.track_id === high.track_id);
check("…or each track and bus by itself", each?.ok && each.tracks.length === 3 && !!lowOne && !!highOne, JSON.stringify(each?.tracks?.map((t) => [t.name, t.lufs])));
const lows = (t) => Math.max(t.tone_db.sub_20_60hz, t.tone_db.bass_60_150hz);
check("…with the kick low and the koto high", lowOne && highOne && lows(lowOne) > -3 && lows(highOne) < -20, JSON.stringify([lowOne?.tone_db, highOne?.tone_db]));
const only = await call("measure_sound", { what: "tracks", track_ids: [high.track_id], from_bar: 2, to_bar: 3 });
check("…or some tracks, for some bars", only?.ok && only.tracks.length === 1 && Math.abs(only.tracks[0].seconds - 4) < 0.05, JSON.stringify(only?.tracks?.map((t) => [t.name, t.seconds])));
s = await state();
check("measuring changes nothing: no mutes left, no undo step", s.tracks.every((t) => !t.mute) && s.undoName === undoWas, JSON.stringify([s.undoName, undoWas, s.tracks.map((t) => t.mute)]));
await call("set_volume", { track_id: "master", db: -6 });
const quieter = await call("measure_sound");
check("the master 6 dB down measures 6 dB down", Math.abs(mixed.mix.lufs - quieter.mix.lufs - 6) < 0.15, `${mixed.mix.lufs} -> ${quieter.mix.lufs}`);
const past = await call("measure_sound", { from_bar: 90 });
check("bars after the end are refused with a reason", past?.ok === false && /ends before/.test(past.error), past?.error);
await app.send({ type: "ai.endTurn" });
const together = await app.send({ type: "ai.run", turn: "both", calls: [{ name: "measure_sound", args: {} }] });
check("it can't be one of several calls in one go", together.results?.[0]?.ok === false && /by itself/.test(together.results[0].error), JSON.stringify(together.results));

await app.send({ type: "project.new", discardChanges: true });
app.close();
