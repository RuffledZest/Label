// The README's pictures (docs/images): builds a small song through the commands the window sends, and
// takes them from the running app, so they can be made again whenever the window changes.
//
// Usage: Label running with the DevTools port (tests/e2e/README.md), nobody using it, then
//   node tools/readme-pictures.mjs [voicebank folder] [output folder]
// Without a voicebank it's the tests' own (a made-up voice: tests/e2e/run-all.mjs writes it). The song
// is in a temporary folder, removed at the end. Use a Release build: a Debug one is slow enough for the
// status bar to show gaps in the sound. Look at the pictures before committing them.
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "../tests/e2e/cdp.mjs";

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), "..");
const testVoice = path.join(root, "tests", "e2e", ".work", "voice", "Label Test Voice");
const [voiceFolder = testVoice, out = path.join(root, "docs", "images")] = process.argv.slice(2);
if (!fs.existsSync(voiceFolder)) throw new Error(`No voicebank at ${voiceFolder}: run tests/e2e/run-all.mjs --only vocal-test once, or name one.`);
fs.mkdirSync(out, { recursive: true });
const work = fs.mkdtempSync(path.join(os.tmpdir(), "label-pictures-"));

const app = await connect();
const must = async (command) => {
  const reply = await app.send(command);
  if (!reply.ok) throw new Error(`${command.type}: ${reply.error}`);
  return reply;
};
const state = async () => (await must({ type: "project.state" })).state;
const waitFor = async (test, ms = 20000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await test()) return;
  throw new Error(`Waited too long for: ${test}`);
};

// ---- The song: 16 bars of A minor, written for this ---------------------------------------------------
const bpm = 92, beat = 60 / bpm, bar = 4 * beat;
const chords = [[57, 60, 64], [53, 57, 60], [55, 60, 64], [55, 59, 62]];
/** Notes as [pitch, start, length, velocity], in beats. */
const notes = (list) => list.map(([pitch, start, length, velocity = 96]) => ({ pitch, start, length, velocity }));

await must({ type: "project.new", discardChanges: true });
await must({ type: "tempo.set", bpm });
await must({ type: "song.setKey", root: 9, scale: "Minor" });

const track = async (preset, name, parts, db = 0) => {
  const { id } = await must({ type: "track.add", kind: "instrument", preset });
  await must({ type: "track.rename", id, name });
  await must({ type: "track.setVolume", id, db });
  for (const { from, bars, list, called } of parts) {
    const clip = await must({ type: "clip.addMidi", trackId: id, start: from * bar, length: bars * bar });
    await must({ type: "clip.setNotes", id: clip.id, notes: notes(list) });
    await must({ type: "clip.rename", id: clip.id, name: called });
  }
  return id;
};
const each = (bars, make) => Array.from({ length: bars }, (_, b) => make(b * 4, chords[b % 4], b)).flat();
const beatOf = (bars, full) => each(bars, (at, _, b) => [
  [36, at, 0.2, 118], [36, at + 2.5, 0.2, 96], [38, at + 1, 0.2, 108], [38, at + 3, 0.2, 112],
  ...Array.from({ length: 8 }, (_, i) => [full && i === 7 && b % 2 ? 46 : 42, at + i / 2, 0.1, i % 2 ? 58 : 84]),
  ...(full && b % 4 === 0 ? [[49, at, 0.3, 96]] : []),
]);
const drums = await track("drums", "Drums", [{ from: 4, bars: 4, list: beatOf(4, false), called: "Verse beat" }, { from: 8, bars: 8, list: beatOf(8, true), called: "Chorus beat" }], -4);
const bassOf = (bars) => each(bars, (at, c) => [0, 1.5, 2, 3.5].map((o, i) => [c[0] - 24 + (i === 3 ? 7 : 0), at + o, 0.45, 98]));
const bass = await track("bass", "Bass", [{ from: 4, bars: 4, list: bassOf(4), called: "Bass" }, { from: 8, bars: 8, list: bassOf(8), called: "Bass" }], -5);
const keys = await track("electric-piano", "Electric Piano", [
  { from: 0, bars: 4, list: each(4, (at, c) => [...c, c[0] + 12, c[2], c[1]].map((p, i) => [p, at + i * 0.5, 0.9, i ? 74 : 90])), called: "Intro" },
  { from: 4, bars: 12, list: each(12, (at, c) => c.flatMap((p) => [[p, at, 1.4, 84], [p, at + 1.5, 2.2, 72]])), called: "Chords" },
], -7);
const strings = await track("strings", "Strings", [{ from: 8, bars: 8, list: each(8, (at, c) => c.map((p) => [p + 12, at, 3.9, 80])), called: "Strings" }], -12);

// The voice under a plain name.
const voice = path.join(work, "Demo Voice");
fs.cpSync(voiceFolder, voice, { recursive: true });
if (voiceFolder === testVoice) fs.writeFileSync(path.join(voice, "character.txt"), "name=Demo Voice\n");
const { id: vocal } = await must({ type: "track.add", kind: "vocal" });
await must({ type: "track.rename", id: vocal, name: "Lead Vocal" });
await must({ type: "vocal.setVoice", trackId: vocal, path: voice });
const sing = (from, line) => line.map(([lyric, pitch, start, length, vibratoDepth]) => ({ lyric, pitch, start: start + from, length, velocity: 100, ...(vibratoDepth ? { vibratoDepth, vibratoRate: 5.4, vibratoDelay: 0.3 } : {}) }));
const lines = [
  [["さ", 69, 0, 1], ["く", 69, 1, 1], ["ら", 71, 2, 2, 0.3], ["さ", 72, 4, 1], ["く", 71, 5, 1], ["ら", 69, 6, 1.75, 0.35]],
  [["み", 64, 8, 0.5], ["な", 65, 8.5, 0.5], ["と", 67, 9, 1], ["の", 69, 10, 2, 0.3], ["そ", 71, 12, 1], ["ら", 69, 13, 1], ["に", 67, 14, 1.75, 0.35]],
];
const sung = async (from, called, up = 0) => {
  const clip = await must({ type: "clip.addMidi", trackId: vocal, start: from * bar, length: 4 * bar });
  await must({ type: "clip.setNotes", id: clip.id, notes: lines.flatMap((l) => sing(0, l)).map((n) => ({ ...n, pitch: n.pitch + up })) });
  await must({ type: "clip.rename", id: clip.id, name: called });
  return clip.id;
};
const verse = await sung(4, "Verse");
await sung(8, "Chorus", 3);
await must({ type: "clip.setCurve", id: verse, param: "volume", points: [0, -6, 1, -1, 6, 0, 7.6, -5, 8, -4, 10, 0, 15.6, -6] });

// A recording: slow waves of noise (rain), so there is audio on the timeline too.
const rain = path.join(work, "Rain.wav");
{
  const rate = 48000, frames = Math.round(8 * bar * rate), wav = Buffer.alloc(44 + frames * 2);
  wav.write("RIFF", 0); wav.writeUInt32LE(36 + frames * 2, 4); wav.write("WAVEfmt ", 8); wav.writeUInt32LE(16, 16); wav.writeUInt16LE(1, 20); wav.writeUInt16LE(1, 22);
  wav.writeUInt32LE(rate, 24); wav.writeUInt32LE(rate * 2, 28); wav.writeUInt16LE(2, 32); wav.writeUInt16LE(16, 34); wav.write("data", 36); wav.writeUInt32LE(frames * 2, 40);
  let seed = 7, low = 0;
  for (let i = 0; i < frames; i++) {
    seed = (seed * 1103515245 + 12345) % 2147483648;
    low += 0.12 * (seed / 1073741824 - 1 - low);
    const t = i / rate, swell = 0.35 + 0.3 * Math.sin((2 * Math.PI * t) / (2 * bar)) ** 2 + 0.2 * Math.sin((2 * Math.PI * t) / 1.7) ** 6;
    wav.writeInt16LE(Math.round(Math.max(-1, Math.min(1, low * swell * 2.4)) * 32767), 44 + i * 2);
  }
  fs.writeFileSync(rain, wav);
}
await must({ type: "project.import", paths: [rain], start: 0 });
const rainTrack = (await state()).tracks.find((t) => t.name === "Rain").id;
await must({ type: "track.setVolume", id: rainTrack, db: -16 });

const { busId } = await must({ type: "send.add", trackId: vocal, newBus: true, effect: "reverb", db: -14 });
await must({ type: "send.add", trackId: keys, busId, db: -18 });
if (busId) await must({ type: "track.rename", id: busId, name: "Reverb" });
for (const [target, effect] of [[vocal, "eq"], [vocal, "compressor"], [keys, "chorus"], [bass, "compressor"], [strings, "filter"], ["master", "limiter"]]) await must({ type: "plugin.add", target, effect });
for (const [id, pan] of [[keys, -0.25], [strings, 0.3]]) await must({ type: "track.setPan", id, pan });
const { id: folder } = await must({ type: "track.add", kind: "folder", tracks: [drums, bass] });
await must({ type: "track.rename", id: folder, name: "Rhythm" });
for (const [at, name] of [[0, "Intro"], [16, "Verse"], [32, "Chorus"]]) await must({ type: "marker.add", beat: at, name });
await must({ type: "project.saveAs", path: path.join(work, "Harbour.label") });

// ---- The pictures --------------------------------------------------------------------------------------
const key = async (k, code, windowsVirtualKeyCode) => {
  for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: k, code, windowsVirtualKeyCode });
  await sleep(500);
};
const press = async (js, times = 1) => {
  const b = JSON.parse(await app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`));
  if (!b) throw new Error(`Nothing to press: ${js}`);
  const at = { x: b.x + Math.min(b.width / 2, 60), y: b.y + b.height / 2, button: "left" };
  for (let clickCount = 1; clickCount <= times; clickCount++) for (const type of ["mousePressed", "mouseReleased"]) await app.call("Input.dispatchMouseEvent", { ...at, type, clickCount, buttons: type === "mousePressed" ? 1 : 0 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x: 640, y: 4 });
  await sleep(500);
};
const picture = async (name) => app.screenshot(path.join(out, `${name}.png`));
/** The song playing (its meters moving), at a time. */
const playing = async (from, name) => {
  await must({ type: "transport.seek", time: from });
  await must({ type: "transport.play" });
  await sleep(1500);
  await picture(name);
  await must({ type: "transport.stop" });
};

await app.call("Emulation.setDeviceMetricsOverride", { width: 1440, height: 900, deviceScaleFactor: 1.25, mobile: false });
try {
  await waitFor(async () => { const v = (await state()).tracks.find((t) => t.id === vocal); return v.clips.every((c) => !c.vocal?.rendering); }).catch(() => {});
  await sleep(4000); // the singing is made in the background
  await key("z", "KeyZ", 90); // the whole song
  await playing(5 * bar, "arrange");
  await key("x", "KeyX", 88);
  await playing(9 * bar, "mixer");
  await key("x", "KeyX", 88);
  await press(`document.querySelector('[data-clip-id="${verse}"]')`, 2);
  await sleep(1500);
  await picture("vocal-editor");
  await key("Escape", "Escape", 27);
} finally {
  await app.call("Emulation.clearDeviceMetricsOverride");
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(500);
  fs.rmSync(work, { recursive: true, force: true });
  app.close();
}
for (const name of fs.readdirSync(out)) console.log(name, `${Math.round(fs.statSync(path.join(out, name)).size / 1024)} KB`);
