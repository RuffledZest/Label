import { fileURLToPath } from "node:url";
// M2's "done when": a beat with drums, bass and a VST3 synth exports as a 24-bit WAV.
// Drums are audio loops (kick, snare, hat) generated here; bass is the built-in Bass; the synth is
// the test VST3 from tests/fixtures, sent to a reverb bus; a limiter sits on the master.
// Usage: node m2-beat-test.mjs [where-to-save.label]   (app running with the DevTools port)
// With a path, the finished song is also saved there (to open and listen to).
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const media = path.join(scratch, "m2-beat");
const fixtures = path.resolve(here, "..", "..", "build", "windows", "tests", "fixtures");
const keepAt = process.argv[2];
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;

// ---- One-bar drum loops (120 BPM, 4/4: one bar = 2 s) --------------------------------------
const rate = 48000;
const bar = 2;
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
const loop = (hits, voice) => {
  const out = new Float64Array(bar * rate);
  for (const beat of hits) {
    const start = Math.round(beat * 0.5 * rate);
    for (let i = 0; start + i < out.length && i < 0.4 * rate; i++) out[start + i] += voice(i / rate);
  }
  return [...out];
};
fs.mkdirSync(media, { recursive: true });
const kick = path.join(media, "Kick.wav");
const snare = path.join(media, "Snare.wav");
const hat = path.join(media, "Hat.wav");
writeWav(kick, loop([0, 2, 2.5], (t) => 0.8 * Math.sin(2 * Math.PI * (50 * t + 60 * (1 - Math.exp(-t * 30)))) * Math.exp(-t * 9)));
writeWav(snare, loop([1, 3], (t) => (0.45 * noise() + 0.3 * Math.sin(2 * Math.PI * 190 * t)) * Math.exp(-t * 18)));
let last = 0;
writeWav(hat, loop([0, 0.5, 1, 1.5, 2, 2.5, 3, 3.5], (t) => {
  const n = noise(); const hp = n - last; last = n; // crude high-pass
  return 0.2 * hp * Math.exp(-t * 60);
}));

// ---- The song -------------------------------------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });

const scan = await app.send({ type: "plugins.scan", folders: [fixtures] });
const vstSynth = scan.plugins?.find((p) => p.name === "Label Test Synth");
check("the VST3 synth is available", !!vstSynth);

const bars = 4;
const starts = Array.from({ length: bars }, (_, i) => i * bar);
const drumTracks = [];
for (const [file, name] of [[kick, "Kick"], [snare, "Snare"], [hat, "Hat"]]) {
  const first = await app.send({ type: "project.import", paths: [file], start: 0 });
  const s = await state();
  const track = s.tracks.find((t) => t.clips.some((c) => c.id === first.clipIds?.[0]));
  for (const start of starts.slice(1)) await app.send({ type: "project.import", paths: [file], start, trackId: track.id });
  await app.send({ type: "track.rename", id: track.id, name });
  drumTracks.push(track.id);
}
check("drums: kick, snare and hat loops over four bars", (await state()).tracks.filter((t) => t.kind === "audio").every((t) => t.clips.length === bars));

// Bass: root notes on eighths (C, C, Eb, F per bar), one clip over four bars.
const bass = await app.send({ type: "track.add", kind: "instrument", preset: "bass" });
const bassClip = await app.send({ type: "clip.addMidi", trackId: bass.id, start: 0, length: bars * bar });
const roots = [36, 36, 39, 41];
await app.send({
  type: "clip.setNotes",
  id: bassClip.id,
  notes: Array.from({ length: bars * 8 }, (_, i) => ({ pitch: roots[Math.floor(i / 2) % 4], start: i * 0.5, length: 0.4, velocity: i % 2 ? 90 : 115 })),
});

// VST3 synth: a chord per bar, sent to a reverb bus.
const synth = await app.send({ type: "track.add", kind: "instrument", plugin: vstSynth?.id });
check("VST3 synth track created", synth.ok, synth.error);
const synthClip = await app.send({ type: "clip.addMidi", trackId: synth.id, start: 0, length: bars * bar });
const chords = [[60, 63, 67], [58, 63, 67], [56, 60, 63], [55, 58, 62]];
await app.send({
  type: "clip.setNotes",
  id: synthClip.id,
  notes: chords.flatMap((chord, b) => chord.map((pitch) => ({ pitch, start: b * 4, length: 3.5, velocity: 80 }))),
});
await app.send({ type: "track.setVolume", id: synth.id, db: -8 });
const send = await app.send({ type: "send.add", trackId: synth.id, newBus: true, effect: "reverb", db: -4 });
check("synth sends to a reverb bus", send.ok, send.error);

// Master limiter.
await app.send({ type: "plugin.add", target: "master", effect: "limiter" });

// ---- Export ---------------------------------------------------------------------------------
const exportTo = async (name) => {
  const out = path.join(scratch, name);
  fs.rmSync(out, { force: true });
  const r = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
  return r.ok ? out : null;
};
const read24 = (file) => {
  const buf = fs.readFileSync(file);
  const fmt = buf.indexOf("fmt ");
  const bits = buf.readUInt16LE(fmt + 22);
  const channels = buf.readUInt16LE(fmt + 10);
  const data = buf.indexOf("data") + 8;
  let peak = 0, sum = 0, n = 0;
  for (let i = data; i + 3 <= buf.length; i += 3, n++) {
    const v = buf.readIntLE(i, 3) / 8388608;
    peak = Math.max(peak, Math.abs(v));
    sum += v * v;
  }
  return { bits, channels, seconds: n / channels / 48000, peak, rms: Math.sqrt(sum / Math.max(1, n)) };
};

const full = await exportTo("m2-beat.wav");
const mix = full ? read24(full) : null;
check("the beat exports as a 24-bit WAV", mix?.bits === 24 && mix.channels === 2, JSON.stringify(mix && { bits: mix.bits, channels: mix.channels }));
check("it is the whole song plus a tail", mix && mix.seconds >= bars * bar && mix.seconds < bars * bar + 5, `${mix?.seconds.toFixed(2)} s`);
const peakDb = mix ? 20 * Math.log10(mix.peak) : -999;
check("loud but never over the limiter's -1 dB ceiling", peakDb <= -0.95 && peakDb > -12, `peak ${peakDb.toFixed(2)} dBFS`);

// Each part is really in the mix: solo it and export.
const parts = [
  ["kick", drumTracks[0]], ["snare", drumTracks[1]], ["hat", drumTracks[2]],
  ["bass", bass.id], ["VST3 synth", synth.id],
];
for (const [name, id] of parts) {
  await app.send({ type: "track.setSolo", id, on: true });
  const file = await exportTo(`m2-${name.replace(/\W/g, "")}.wav`);
  const r = file ? read24(file) : null;
  check(`${name} is heard`, r && r.rms > 0.002, `rms ${r?.rms.toFixed(4)}`);
  await app.send({ type: "track.setSolo", id, on: false });
}

if (keepAt) {
  fs.rmSync(keepAt, { recursive: true, force: true });
  check(`saved to ${keepAt}`, (await app.send({ type: "project.saveAs", path: keepAt })).ok);
  fs.copyFileSync(full, keepAt.replace(/\.label$/, ".wav"));
}

// Clean up: new song, take the test plugins off the user's list.
await app.send({ type: "project.new", discardChanges: true });
for (const p of scan.plugins ?? []) if (p.name.startsWith("Label Test")) await app.send({ type: "plugins.forget", id: p.id });
await sleep(3000); // settings are written 2 s after a change
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
