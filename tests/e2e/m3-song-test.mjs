import { fileURLToPath } from "node:url";
// M3's "done when": a voice sings a typed lyric line in time with the M2 beat.
// The singer is the synthetic test voicebank (Label never ships voices; with Kasane Teto, pick her
// folder instead). The beat is M2's: drum loops and the built-in Bass at 120 BPM. The lyric line is
// typed into the piano roll's Lyrics box, as a user would.
// Usage: node m3-song-test.mjs [where-to-save.label]   (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const media = path.join(scratch, "m3-song");
const voice = path.join(scratch, "voice", "Label Test Voice");
const keepAt = process.argv[2];
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const click = async (x, y, clickCount = 1) => { await mouse("mousePressed", x, y, 1, clickCount); await mouse("mouseReleased", x, y, 0, clickCount); await sleep(250); };
const key = async (k, code, vk) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk });
  await sleep(250);
};

// ---- The M2 beat: drum loops and bass, four bars at 120 BPM (a bar is 2 s) --------------------
const rate = 48000, bar = 2, bars = 4;
const writeWav = (file, samples) => {
  const data = Buffer.alloc(samples.length * 2);
  samples.forEach((v, i) => data.writeInt16LE(Math.round(Math.max(-1, Math.min(1, v)) * 32767), i * 2));
  const h = Buffer.alloc(44);
  h.write("RIFF", 0); h.writeUInt32LE(36 + data.length, 4); h.write("WAVE", 8); h.write("fmt ", 12);
  h.writeUInt32LE(16, 16); h.writeUInt16LE(1, 20); h.writeUInt16LE(1, 22); h.writeUInt32LE(rate, 24);
  h.writeUInt32LE(rate * 2, 28); h.writeUInt16LE(2, 32); h.writeUInt16LE(16, 34); h.write("data", 36); h.writeUInt32LE(data.length, 40);
  fs.writeFileSync(file, Buffer.concat([h, data]));
};
let seed = 1;
const noise = () => ((seed = (seed * 1103515245 + 12345) % 2147483648) / 1073741824 - 1);
const loop = (hits, sound) => {
  const out = new Float64Array(bar * rate);
  for (const beat of hits) {
    const start = Math.round(beat * 0.5 * rate);
    for (let i = 0; start + i < out.length && i < 0.4 * rate; i++) out[start + i] += sound(i / rate);
  }
  return [...out];
};
fs.mkdirSync(media, { recursive: true });
const drums = {
  Kick: loop([0, 2, 2.5], (t) => 0.8 * Math.sin(2 * Math.PI * (50 * t + 60 * (1 - Math.exp(-t * 30)))) * Math.exp(-t * 9)),
  Snare: loop([1, 3], (t) => (0.45 * noise() + 0.3 * Math.sin(2 * Math.PI * 190 * t)) * Math.exp(-t * 18)),
};
let last = 0;
drums.Hat = loop([0, 0.5, 1, 1.5, 2, 2.5, 3, 3.5], (t) => { const n = noise(); const hp = n - last; last = n; return 0.2 * hp * Math.exp(-t * 60); });

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
for (const [name, samples] of Object.entries(drums)) {
  const file = path.join(media, `${name}.wav`);
  writeWav(file, samples);
  const first = await app.send({ type: "project.import", paths: [file], start: 0 });
  const track = (await state()).tracks.find((t) => t.clips.some((c) => c.id === first.clipIds?.[0]));
  for (let b = 1; b < bars; b++) await app.send({ type: "project.import", paths: [file], start: b * bar, trackId: track.id });
  await app.send({ type: "track.rename", id: track.id, name });
  await app.send({ type: "track.setVolume", id: track.id, db: -4 });
}
const bass = await app.send({ type: "track.add", kind: "instrument", preset: "bass" });
const bassClip = await app.send({ type: "clip.addMidi", trackId: bass.id, start: 0, length: bars * bar });
const roots = [45, 45, 41, 43]; // A, A, F, G: under the melody
await app.send({
  type: "clip.setNotes",
  id: bassClip.id,
  notes: Array.from({ length: bars * 8 }, (_, i) => ({ pitch: roots[Math.floor(i / 8)], start: i * 0.5, length: 0.4, velocity: i % 2 ? 85 : 105 })),
});
await app.send({ type: "track.setVolume", id: bass.id, db: -6 });

// ---- The singer -----------------------------------------------------------------------------
const vocal = await app.send({ type: "track.add", kind: "vocal" });
check("a vocal track is added", vocal.ok);
check("its voice is the test voicebank", (await app.send({ type: "vocal.setVoice", trackId: vocal.id, path: voice })).ok);
const clip = await app.send({ type: "clip.addMidi", trackId: vocal.id, start: 0, length: bars * bar });

// Two phrases of six notes (beats), with a breath between: bars 1-2 and bars 3-4.
const phrase = (fromBeat, pitches, lengths) => {
  let at = fromBeat;
  return pitches.map((pitch, i) => { const n = { pitch, start: at, length: lengths[i], velocity: 100 }; at += lengths[i]; return n; });
};
const melody = [
  ...phrase(0, [69, 69, 71, 69, 69, 71], [1, 1, 2, 1, 1, 1]), // ends at 3.5 s: a breath before 4 s
  ...phrase(8, [69, 71, 72, 71, 69, 65], [1, 1, 1, 1, 1.5, 2.5]),
];
await app.send({ type: "clip.setNotes", id: clip.id, notes: melody });
await sleep(400);

// Type the lyric line in the piano roll, as a user would.
const clipBox = await rect(`[data-clip-id="${clip.id}"]`);
await click(clipBox.left + 20, clipBox.top + 40);
await click(clipBox.left + 20, clipBox.top + 40, 2);
await sleep(500);
const lyricsButton = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.piano-roll-bar button')].find(b => b.textContent === 'Lyrics…')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
check("the vocal clip opens in the piano roll with a Lyrics box", lyricsButton !== null);
await click(lyricsButton.left + 10, lyricsButton.top + 8);
const line = "さくら さくら そらに さくら";
await app.call("Input.insertText", { text: line });
await key("Enter", "Enter", 13);
await key("Escape", "Escape", 27);
await sleep(300);

const sung = [...(await state()).tracks.find((t) => t.id === vocal.id).clips[0].notes].sort((a, b) => a.start - b.start);
check("the typed line is on the notes, one syllable each", sung.map((n) => n.lyric).join("") === line.replace(/ /g, ""), sung.map((n) => n.lyric).join(" "));

// Rendering happens in the background; export waits for it anyway.
const t0 = Date.now();
let v;
while (Date.now() - t0 < 60000) {
  v = (await state()).tracks.find((t) => t.id === vocal.id).vocal;
  if (v.phrases > 0 && v.rendered === v.phrases) break;
  await sleep(200);
}
check("both phrases render", v.phrases === 2 && v.rendered === 2 && v.missing.length === 0, `${JSON.stringify(v)} in ${Date.now() - t0} ms`);

// ---- Export ---------------------------------------------------------------------------------
await app.send({ type: "plugin.add", target: "master", effect: "limiter" });
const exportTo = async (name) => {
  const out = path.join(scratch, name);
  fs.rmSync(out, { force: true });
  const r = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
  return r.ok ? out : null;
};
const read24 = (file) => {
  const buf = fs.readFileSync(file);
  const fmt = buf.indexOf("fmt ");
  const channels = buf.readUInt16LE(fmt + 10);
  const bits = buf.readUInt16LE(fmt + 22);
  const data = buf.indexOf("data") + 8;
  const frames = Math.floor((buf.length - data) / 3 / channels);
  const left = new Float64Array(frames);
  for (let i = 0; i < frames; i++) left[i] = buf.readIntLE(data + i * 3 * channels, 3) / 8388608;
  return { bits, channels, left };
};
const rmsAt = (x, from, to) => {
  let sum = 0; const a = Math.floor(from * rate), b = Math.min(x.length, Math.floor(to * rate));
  for (let i = a; i < b; i++) sum += x[i] * x[i];
  return Math.sqrt(sum / Math.max(1, b - a));
};

const mixFile = await exportTo("m3-song.wav");
const mix = mixFile ? read24(mixFile) : null;
check("the song exports as a 24-bit WAV", mix?.bits === 24 && mix.channels === 2);

await app.send({ type: "track.setSolo", id: vocal.id, on: true });
const soloFile = await exportTo("m3-vocal.wav");
await app.send({ type: "track.setSolo", id: vocal.id, on: false });
const solo = soloFile ? read24(soloFile).left : new Float64Array();
check("the voice is heard in the export", rmsAt(solo, 0.1, 3.4) > 0.02, `rms ${rmsAt(solo, 0.1, 3.4).toFixed(4)}`);
check("it breathes between the phrases", rmsAt(solo, 3.62, 3.84) < 0.2 * rmsAt(solo, 0.5, 3.0), `${rmsAt(solo, 3.62, 3.84).toFixed(4)} vs ${rmsAt(solo, 0.5, 3.0).toFixed(4)}`);

// In time: each phrase's voice starts at its first note (a consonant may lead by its preutterance).
const onset = (from, to) => {
  let peak = 0;
  for (let t = from; t < to; t += 0.005) peak = Math.max(peak, rmsAt(solo, t, t + 0.01));
  for (let t = from; t < to; t += 0.005) if (rmsAt(solo, t, t + 0.01) > 0.2 * peak) return t;
  return null;
};
for (const [label, noteStart] of [["first phrase", 0.0], ["second phrase", 4.0]]) {
  const at = onset(Math.max(0, noteStart - 0.4), noteStart + 1.0);
  check(`the ${label} starts on its beat`, at !== null && at >= noteStart - 0.16 && at <= noteStart + 0.05, `onset ${at?.toFixed(3)} s for a note at ${noteStart} s`);
}

if (keepAt) {
  fs.rmSync(keepAt, { recursive: true, force: true });
  check(`saved to ${keepAt}`, (await app.send({ type: "project.saveAs", path: keepAt })).ok);
  fs.copyFileSync(mixFile, keepAt.replace(/\.label$/, ".wav"));
}

await app.send({ type: "project.new", discardChanges: true });
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
