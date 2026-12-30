// Kept sound: a saved song's track with a third-party plugin is rendered while Label is idle, and plays
// that render when the song opens without the plugin. On the test synth from tests/fixtures.
// Usage: node kept-sound-test.mjs   (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";
import { fixturesDir } from "./platform.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
if (!fs.existsSync(fixturesDir)) {
  console.log("FAIL  test plugins not built (cmake --build --preset windows-debug builds them)");
  process.exit(0);
}
const work = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
fs.mkdirSync(work, { recursive: true });
const bundle = path.join(work, `Kept ${Date.now()}.label`);
const kept = path.join(bundle, "kept");
const call = async (name, args = {}) => (await app.send({ type: "ai.call", name, args })).result;
const state = async () => (await app.send({ type: "project.state" })).state;
const files = () => (fs.existsSync(kept) ? fs.readdirSync(kept).filter((f) => f.endsWith(".wav")) : []);
const until = async (ready, ms) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(250)) if (await ready()) return true;
  return false;
};
const had = new Set((await app.send({ type: "plugins.list" })).plugins.map((p) => p.id));
const before = (await app.send({ type: "editing.settings" })).keepTracks;

try {
  await app.send({ type: "editing.set", keepTracks: true });
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "plugins.scan", folders: [fixturesDir] });
  await app.send({ type: "ai.beginTurn" });
  const synth = (await call("list_plugins", { find: "Label Test Synth" })).plugins.find((p) => p.name === "Label Test Synth");
  const track = await call("add_track", { kind: "instrument", preset: "koto", name: "Lead" });
  await call("set_sound", { track_id: track.track_id, plugin_id: synth.plugin_id });
  const clip = await call("add_midi_clip", { track_id: track.track_id, start_beat: 0, length_beats: 4 });
  await call("set_notes", { clip_id: clip.clip_id, notes: [{ pitch: 69, start: 0, length: 3, velocity: 100 }] });
  const live = await call("measure_sound", { what: "mix" });
  check("it sounds, with its plugin", live.mix?.lufs > -40, JSON.stringify(live.mix));
  await app.send({ type: "ai.endTurn" });
  const saved = await app.send({ type: "project.saveAs", path: bundle });
  check("the song is saved", saved.ok, JSON.stringify(saved));
  check("nothing is rendered while the user has only just stopped", files().length === 0);

  check("left alone, Label keeps the track's sound", await until(() => fs.existsSync(path.join(kept, "kept.json")) && files().length === 1, 40000), files().join());
  const now = await state();
  check("the song isn't changed by it", now.dirty === false && now.tracks.length === 1 && !now.tracks[0].frozen);

  // The same song on a computer without the synth: another plugin id, and a file that isn't there.
  await app.send({ type: "project.new", discardChanges: true });
  const file = path.join(bundle, "project.json");
  const song = JSON.parse(fs.readFileSync(file, "utf8"));
  const plugin = song.tracks[0].plugins[0];
  plugin.state = plugin.state
    .replace(/\b(uid|uniqueId)="([0-9a-f]+)"/g, (_, key, id) => `${key}="${((parseInt(id, 16) ^ 0x5a5a5a5a) >>> 0).toString(16)}"`)
    .replaceAll(".vst3", "-gone.vst3")
    .replaceAll("Label Test Synth", "Gone Synth");
  plugin.name = "Gone Synth";
  fs.writeFileSync(file, JSON.stringify(song));

  const opened = await app.send({ type: "project.open", path: bundle });
  check("opening says the track plays its kept sound", (opened.warnings ?? []).some((w) => /^Gone Synth isn.t available, so .+ plays the sound kept from when it was\./.test(w)), JSON.stringify(opened.warnings));
  let there = await state();
  check("the track shows as frozen, and there's nothing to save", there.tracks[0].frozen === true && there.dirty === false, JSON.stringify([there.tracks[0].frozen, there.dirty]));
  await app.send({ type: "ai.beginTurn" });
  const reply = await app.send({ type: "ai.call", name: "measure_sound", args: { what: "mix" } });
  await app.send({ type: "ai.endTurn" });
  const heard = reply.result?.mix;
  check("it is as loud as it was with the plugin", Math.abs(heard?.lufs - live.mix?.lufs) < 0.2, JSON.stringify([live.mix?.lufs, heard]));

  const file1 = files()[0];
  await app.send({ type: "project.save" });
  check("saved there, the song isn't saved as frozen", !JSON.parse(fs.readFileSync(file, "utf8")).tracks[0].freeze);
  await sleep(14000);
  check("and the good sound isn't replaced", files().length === 1 && files()[0] === file1, files().join());

  await app.send({ type: "track.unfreeze", id: there.tracks[0].id });
  there = await state();
  check("unfreezing it plays it live, without the plugin", !there.tracks[0].frozen);

  await app.send({ type: "editing.set", keepTracks: false });
  check("Settings switches it off", (await app.send({ type: "editing.settings" })).keepTracks === false);
} finally {
  await app.send({ type: "editing.set", keepTracks: before });
  await app.send({ type: "project.new", discardChanges: true });
  for (const p of (await app.send({ type: "plugins.list" })).plugins ?? []) if (!had.has(p.id)) await app.send({ type: "plugins.forget", id: p.id });
  app.close();
  await sleep(500);
  fs.rmSync(bundle, { recursive: true, force: true, maxRetries: 20, retryDelay: 500 });
}
