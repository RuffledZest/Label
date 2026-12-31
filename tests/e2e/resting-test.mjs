// Resting: a track whose plugins need a lot of time plays its kept sound while nobody touches it, and
// plays live again as soon as somebody does. On the test synth from tests/fixtures, with the limit at 0
// so that it counts as heavy.
// Usage: node resting-test.mjs   (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";
import { fixturesDir } from "./platform.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
if (!fs.existsSync(fixturesDir)) {
  console.log("FAIL  test plugins not built (cmake --build --preset windows-debug builds them)");
  process.exit(0);
}
const work = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
fs.mkdirSync(work, { recursive: true });
const bundle = path.join(work, `Resting ${Date.now()}.label`);
const call = async (name, args = {}) => (await app.send({ type: "ai.call", name, args })).result;
const state = async () => (await app.send({ type: "project.state" })).state;
const track = async (id) => (await state()).tracks.find((t) => t.id === id);
const until = async (ready, ms) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(200)) if (await ready()) return true;
  return false;
};
const had = new Set((await app.send({ type: "plugins.list" })).plugins.map((p) => p.id));
const before = await app.send({ type: "editing.settings" });

try {
  await app.send({ type: "editing.set", keepTracks: true, restAbove: 0 });
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "plugins.scan", folders: [fixturesDir] });
  await app.send({ type: "ai.beginTurn" });
  const plugins = (await call("list_plugins", { find: "Label Test" })).plugins;
  const idOf = (name) => plugins.find((p) => p.name === name).plugin_id;
  const lead = (await call("add_track", { kind: "instrument", preset: "koto", name: "Lead" })).track_id;
  await call("set_sound", { track_id: lead, plugin_id: idOf("Label Test Synth") });
  const gain = (await call("add_effect", { track_id: lead, plugin_id: idOf("Label Test Gain") })).effect_id;
  const clip = (await call("add_midi_clip", { track_id: lead, start_beat: 0, length_beats: 16 })).clip_id;
  await call("set_notes", { clip_id: clip, notes: [{ pitch: 69, start: 0, length: 15, velocity: 100 }] });
  const other = (await call("add_track", { kind: "instrument", preset: "koto", name: "Other" })).track_id;
  await app.send({ type: "ai.endTurn" });
  const gainParam = async () => {
    await app.send({ type: "ai.beginTurn" });
    const read = await call("get_effect", { effect_id: gain, find: "gain" });
    await app.send({ type: "ai.endTurn" });
    return read.params.find((p) => p.name === "Gain");
  };
  const param = (await gainParam()).id;

  // Another track is the current one: the synth isn't waiting to be played.
  await app.send({ type: "midi.setCurrentTrack", id: other });
  await app.send({ type: "project.saveAs", path: bundle });

  const play = async (ms) => {
    await app.send({ type: "transport.seek", time: 0 });
    await app.send({ type: "transport.toggle" });
    await sleep(ms);
  };
  const stop = () => app.send({ type: "transport.toggle" });
  const toRest = () => until(async () => (await track(lead)).resting === true, 60000);

  await play(2500);
  check("it plays live while the song plays", !(await track(lead)).resting);
  // Why a heavy track isn't resting, as the load panel says it.
  const why = async () => (await app.send({ type: "audio.plugins" })).awake.find((a) => a.trackId === lead)?.why;
  check("the load panel says it waits for the song to stop", (await why()) === "playing", await why());
  await stop();
  check("left alone after a save, the heavy track rests", await toRest(), JSON.stringify((await track(lead)).resting));
  const now = await state();
  check("the song isn't changed by it, and nothing can be undone", now.dirty === false && !now.tracks.find((t) => t.id === lead).frozen);
  check("the track shows a mark", await app.evaluate(`!!document.querySelector(".track-resting")`));
  await shot(app, "resting");

  const loads = await app.send({ type: "audio.plugins" });
  check("its plugins take no time, and the load panel says why", !loads.plugins.some((p) => p.trackId === lead) && loads.resting.some((r) => r.trackId === lead), JSON.stringify(loads));

  await play(1500);
  check("it still rests while it plays", (await track(lead)).resting === true);

  // What comes after its sound leaves it at rest.
  await app.send({ type: "track.setVolume", id: lead, db: -5 });
  await app.send({ type: "track.setMute", id: lead, on: true });
  await app.send({ type: "track.setMute", id: lead, on: false });
  await app.send({ type: "track.rename", id: lead, name: "Lead 2" });
  await sleep(300);
  check("its fader, mute and name leave it at rest", (await track(lead)).resting === true);

  // A touch, while playing: heard at once, and not refused.
  const set = await app.send({ type: "plugin.setParam", id: gain, param, value: 0.2 });
  await sleep(300);
  check("moving a plugin's control has it play live, at once", set.ok && !(await track(lead)).resting, JSON.stringify(set));
  await stop();
  check("changed since the save, it stays live", !(await until(async () => (await track(lead)).resting === true, 5000)));
  check("the load panel says it waits for a save", (await why()) === "unsaved", await why());
  await app.evaluate(`document.querySelector(".status-load").click()`);
  check("in words, with its name", await until(() => app.evaluate(`/Lead.*Rests once the song is saved/.test(document.querySelector(".load-panel-awake")?.textContent ?? "")`), 5000));
  await shot(app, "load-panel-awake");
  await app.evaluate(`document.querySelector(".status-load").click()`);

  // Saved again, it rests on its new sound; then undo.
  await app.send({ type: "project.save" });
  check("saved again, it rests on its new sound", await toRest());
  await app.send({ type: "edit.undo" });
  await sleep(300);
  check("undoing the control has it play live", !(await track(lead)).resting && Math.abs((await gainParam()).value - 0.2) > 0.05, JSON.stringify(await gainParam()));

  await app.send({ type: "project.save" });
  await play(1500);
  await stop();
  check("it rests again", await toRest());
  const notes = await app.send({ type: "clip.setNotes", id: clip, notes: [] });
  await sleep(300);
  check("editing its notes isn't refused, and has it play live", notes.ok && !(await track(lead)).resting, JSON.stringify(notes));
  await app.send({ type: "edit.undo" });

  // Undone, the song is as saved: its kept sound holds.
  check("undone, it rests with no new save", await toRest());
  await app.send({ type: "tempo.set", bpm: 100 });
  await sleep(300);
  check("a tempo change isn't refused, and has it play live", !(await track(lead)).resting && (await state()).tempos[0].bpm === 100);
  await app.send({ type: "edit.undo" });

  check("it rests once more", await toRest());
  await app.send({ type: "midi.setCurrentTrack", id: lead });
  await sleep(300);
  check("selecting the instrument has it ready to play", !(await track(lead)).resting);
  check("the load panel says it is selected", (await why()) === "selected", await why());
  await app.send({ type: "midi.setCurrentTrack", id: other });

  check("and it rests when another is selected", await toRest());

  // By hand: the moon clicked keeps it live; Rest Now has even a light, selected track rest.
  await app.evaluate(`document.querySelector(".track-resting").click()`);
  check("clicking the moon has it play live, and it stays so", !(await until(async () => (await track(lead)).resting === true, 6000)));
  check("the load panel says the user had it play live", (await why()) === "live", await why());
  await app.send({ type: "editing.set", restAbove: 100 });
  await app.send({ type: "midi.setCurrentTrack", id: lead });
  const asked = await app.send({ type: "track.rest", id: lead });
  check("Rest Now: light and selected, it rests within 5 s", asked.ok && (await until(async () => (await track(lead)).resting === true, 5000)), JSON.stringify(asked));
  await app.send({ type: "midi.setCurrentTrack", id: other });
  await app.send({ type: "midi.setCurrentTrack", id: lead });
  await sleep(300);
  check("selected again, it is ready to play", !(await track(lead)).resting);
  await app.send({ type: "midi.setCurrentTrack", id: other });
  await app.send({ type: "track.setVolume", id: lead, db: -7 });
  const unsaved = await app.send({ type: "track.rest", id: lead });
  check("with unsaved changes, it says to save first", !unsaved.ok && /Save the song/.test(unsaved.error), JSON.stringify(unsaved));
  await app.send({ type: "editing.set", restAbove: 0 });

  // Too heavy for the PC: played live its blocks come late (gaps in the sound); at rest none do.
  await app.send({ type: "clip.setNotes", id: clip, notes: [{ pitch: 0, start: 0, length: 12, velocity: 100 }] });
  const late = async () => {
    await play(1000);
    await app.send({ type: "audio.stats", reset: true });
    await sleep(3000);
    const n = (await app.send({ type: "audio.stats" })).helperLateBlocks;
    await stop();
    return n;
  };
  const liveLate = await late();
  await app.send({ type: "project.save" });
  check("a track too heavy to play rests too", await toRest());
  const restLate = await late();
  check("live its blocks came late, at rest none do", liveLate > 20 && restLate === 0, JSON.stringify([liveLate, restLate]));

  // While the song plays: not in the middle of its sound, but where it is silent.
  await app.send({ type: "clip.setNotes", id: clip, notes: [{ pitch: 69, start: 0, length: 12, velocity: 100 }] });
  await app.send({ type: "project.save" });
  check("changed and saved, it rests", await toRest());
  await app.send({ type: "midi.setCurrentTrack", id: lead });
  await play(300);
  await app.send({ type: "midi.setCurrentTrack", id: other });
  await sleep(4500); // past the three seconds a track stays live once woken
  check("in the middle of its sound it doesn't rest", !(await track(lead)).resting && (await why()) === "sounding", await why());
  check("where it is silent it does, with the song playing", (await until(async () => (await track(lead)).resting === true, 3200)) && (await state()).playing !== false);
  await stop();

  await app.send({ type: "editing.set", keepTracks: false });
  await sleep(300);
  check("switched off in Settings, everything plays live", !(await track(lead)).resting);
} finally {
  await app.send({ type: "editing.set", keepTracks: before.keepTracks, restAbove: before.restAbove });
  await app.send({ type: "project.new", discardChanges: true });
  for (const p of (await app.send({ type: "plugins.list" })).plugins ?? []) if (!had.has(p.id)) await app.send({ type: "plugins.forget", id: p.id });
  app.close();
  await sleep(500);
  fs.rmSync(bundle, { recursive: true, force: true, maxRetries: 20, retryDelay: 500 });
}
