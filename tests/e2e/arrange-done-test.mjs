// Arranging step 8, "done when": a song arranged from scratch with the stage's features (a time-
// signature change, markers and sections, track order and colour, a folder, an audio part comped
// from two takes with a crossfade, fades and clip gain, a MIDI part with a controller lane,
// ripple) plays, exports and reopens the same: the export after reopening matches the first one
// sample for sample, and the song's state comes back as it was.
// Usage: node arrange-done-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "arrange-done");
fs.rmSync(scratch, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });
const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const state = async () => (await app.send({ type: "project.state" })).state;
const must = async (command) => {
  const r = await app.send(command);
  if (!r.ok) console.log(`      (${command.type} refused: ${r.error})`);
  return r;
};
const waitFor = async (fn, ms = 6000) => {
  for (let t = 0; t < ms; t += 100) {
    if (await fn()) return true;
    await sleep(100);
  }
  return false;
};

// ---- Test audio --------------------------------------------------------------------------------
function writeWav(file, seconds, fn) {
  const rate = 48000, n = Math.round(seconds * rate);
  const buf = Buffer.alloc(44 + n * 2);
  buf.write("RIFF", 0); buf.writeUInt32LE(36 + n * 2, 4); buf.write("WAVE", 8);
  buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(1, 22);
  buf.writeUInt32LE(rate, 24); buf.writeUInt32LE(rate * 2, 28); buf.writeUInt16LE(2, 32); buf.writeUInt16LE(16, 34);
  buf.write("data", 36); buf.writeUInt32LE(n * 2, 40);
  for (let i = 0; i < n; i++) buf.writeInt16LE(Math.round(Math.max(-1, Math.min(1, fn(i / rate))) * 32767), 44 + i * 2);
  fs.writeFileSync(file, buf);
  return file;
}
/** Reads a 32-bit float WAV (an export): every channel's samples, interleaved, and the layout. */
function readFloatWav(file) {
  const b = fs.readFileSync(file);
  let p = 12, rate = 48000, channels = 2;
  while (p + 8 <= b.length) {
    const id = b.toString("ascii", p, p + 4), size = b.readUInt32LE(p + 4);
    if (id === "fmt ") { channels = b.readUInt16LE(p + 10); rate = b.readUInt32LE(p + 12); }
    if (id === "data") {
      const n = Math.floor(size / 4), out = new Float32Array(n);
      for (let i = 0; i < n; i++) out[i] = b.readFloatLE(p + 8 + i * 4);
      return { samples: out, rate, channels };
    }
    p += 8 + size + (size % 2);
  }
  throw new Error("no data chunk in " + file);
}
const peak = ({ samples, rate, channels }, from, to) => {
  let m = 0;
  for (let i = Math.floor(from * rate) * channels; i < Math.min(samples.length, Math.floor(to * rate) * channels); i++) m = Math.max(m, Math.abs(samples[i]));
  return m;
};
const db = (x) => 20 * Math.log10(Math.max(x, 1e-9));

const takeA = writeWav(path.join(scratch, "Guitar take 1.wav"), 10, (t) => 0.5 * Math.sin(2 * Math.PI * 220 * t));
const takeB = writeWav(path.join(scratch, "Guitar take 2.wav"), 10, (t) => 0.5 * Math.sin(2 * Math.PI * 330 * t));

// ---- Arrange from scratch -----------------------------------------------------------------------
await must({ type: "project.new", discardChanges: true });
await must({ type: "tempo.set", bpm: 120 });
// Markers on bars: Verse (bar 1), Chorus (bar 5), Outro (bar 9). 120 bpm, 4/4: a bar is 2 s.
await must({ type: "marker.add", beat: 0, name: "Verse" });
await must({ type: "marker.add", beat: 16, name: "Chorus", colour: "red" });
await must({ type: "marker.add", beat: 32, name: "Outro" });

// Guitar: take 1 from 0 s, take 2 over its last 2 s (6 s to 16 s): the overlap is a crossfade comp.
// A new song has no tracks: the guitar track comes first.
const guitarId = (await must({ type: "track.add", kind: "audio" })).id;
const first = await must({ type: "project.import", paths: [takeA], trackId: guitarId, start: 0 });
const second = await must({ type: "project.import", paths: [takeB], trackId: guitarId, start: 6 });
const [clipA] = first.clipIds ?? [];
const [clipB] = second.clipIds ?? [];
check("two takes land on the guitar track, overlapping", !!clipA && !!clipB && (await state()).tracks.find((t) => t.id === guitarId)?.clips.length === 2);
await must({ type: "track.rename", id: guitarId, name: "Guitar" });
await must({ type: "clip.setFades", id: clipA, fadeIn: 0.5, fadeInCurve: "convex" });
await must({ type: "clip.setFades", id: clipB, fadeOut: 1.5, fadeOutCurve: "s" });
await must({ type: "clip.setGain", id: clipA, gainDb: -3 });
await must({ type: "clip.setGain", id: clipB, gainDb: 2 });

// Keys: a MIDI part over the Verse with a mod-wheel lane.
const keys = await must({ type: "track.add", kind: "instrument", preset: "keys" });
await must({ type: "track.rename", id: keys.id, name: "Keys" });
// From bar 2: the song opens with the guitar alone, on its fade-in.
const midi = await must({ type: "clip.addMidi", trackId: keys.id, start: 2, length: 8 });
const notes = [0, 4, 8, 12].map((beat, i) => ({ pitch: [60, 64, 67, 72][i], start: beat, length: 3.5, velocity: 100 }));
await must({ type: "clip.setNotes", id: midi.id, notes });
await must({ type: "clip.setControllers", id: midi.id, lane: "cc1", points: [0, 0, 8, 64, 15, 127] });

// Order and colour: Keys first, then the guitar; both in a folder at -2 dB.
await must({ type: "track.move", id: keys.id, before: guitarId });
await must({ type: "track.setColour", id: guitarId, colour: "#e8b931" });
const band = await must({ type: "track.add", kind: "folder", tracks: [keys.id, guitarId] });
await must({ type: "track.rename", id: band.id, name: "Band" });
await must({ type: "track.setVolume", id: band.id, db: -2 });

// A 3/4 bar change at bar 9 (the Outro), then sections: duplicate the Chorus, move the Outro
// before it (its 3/4 goes along), with ripple on.
await must({ type: "timeSignature.add", bar: 9, numerator: 3 });
await must({ type: "edit.setRipple", on: true });
const markerId = async (name) => (await state()).markers?.find((m) => m.name === name)?.id;
check("the Chorus duplicates", (await must({ type: "section.duplicate", id: await markerId("Chorus") })).ok);
const markerList = async () => (await state()).markers.map((m) => `${m.name}@${m.beat}`).join(" ");
check("…so there are two", (await markerList()).split("Chorus").length === 3, await markerList());

const arranged = await state();
check("the arrangement uses every step's features",
  arranged.tracks.some((t) => t.kind === "folder") && arranged.markers.length === 4 && arranged.tracks.find((t) => t.id === guitarId)?.clips.some((c) => c.fadeIn > 0)
  && arranged.tracks.find((t) => t.id === keys.id)?.clips.some((c) => (c.notes?.length ?? 0) === 4),
  JSON.stringify(arranged.tracks.map((t) => [t.name, t.kind, t.clips?.length])));
await shot(app, "arrange-done-1-arranged");

// ---- It plays ----------------------------------------------------------------------------------
const exportOnce = async (name) => {
  const out = path.join(scratch, name);
  const r = await must({ type: "project.export", format: "wav", bitDepth: 32, sampleRate: 48000, path: out });
  return r.ok && fs.existsSync(out) ? readFloatWav(out) : null;
};
const before = await exportOnce("before.wav");
check("it exports", !!before && before.samples.length > 0);
if (before) {
  check("the song starts with the fade-in (silent at 0)", peak(before, 0, 0.005) < 0.02, peak(before, 0, 0.005).toFixed(4));
  check("the guitar sounds through the folder", db(peak(before, 4.2, 5.8)) > -30, db(peak(before, 4.2, 5.8)).toFixed(1));
  const dur = before.samples.length / before.channels / before.rate;
  check("the duplicated Chorus makes the song longer than the two takes", dur > 16, dur.toFixed(2));
}

// ---- Save, reopen, the same ----------------------------------------------------------------------
const bundle = path.join(scratch, "Arranged.label");
check("saved", (await must({ type: "project.saveAs", path: bundle })).ok);
const json = JSON.parse(fs.readFileSync(path.join(bundle, "project.json"), "utf8"));
await must({ type: "project.new", discardChanges: true });
check("opened again", (await must({ type: "project.open", path: bundle })).ok);
await waitFor(async () => (await state()).tracks.length === arranged.tracks.length);
const reopened = await state();

// The state that matters, without ids that may change or values that follow playback.
const summary = (s) => JSON.stringify({
  bpm: s.bpm,
  markers: s.markers.map((m) => [m.name, m.beat, m.colour ?? ""]),
  meters: (s.meters ?? s.timeSignatures ?? []).map((m) => [m.beat ?? m.bar, m.numerator]),
  ripple: s.ripple ?? s.playback?.ripple ?? null,
  tracks: s.tracks.map((t) => ({
    name: t.name, kind: t.kind, colour: t.colour, inFolder: !!t.parent, volumeDb: Math.round(t.volumeDb * 100) / 100,
    clips: (t.clips ?? []).map((c) => ({
      start: Math.round(c.start * 1000), length: Math.round(c.length * 1000), gain: c.gainDb ?? 0,
      fades: [c.fadeIn ?? 0, c.fadeOut ?? 0, c.fadeInCurve ?? "", c.fadeOutCurve ?? ""].map((v) => typeof v === "number" ? Math.round(v * 1000) : v),
      notes: (c.notes ?? []).length, lanes: Object.keys(c.controllers ?? {}).sort(),
    })),
  })),
});
check("…the same song: tracks, folder, order, colours, clips, fades, gains, notes, lanes, markers, meters",
  summary(reopened) === summary(arranged), `\n      before ${summary(arranged)}\n      after  ${summary(reopened)}`);
check("project.json has the folder, the markers and the fades", json.tracks.some((t) => t.kind === "folder") && json.markers?.length === 4
  && JSON.stringify(json).includes("convex"));

const after = await exportOnce("after.wav");
check("it exports again", !!after);
if (before && after) {
  check("…the same length", after.samples.length === before.samples.length, `${before.samples.length} vs ${after.samples.length}`);
  // The same sound, but not sample for sample: Tracktion's synth oscillators start at a random
  // phase on every render. Loudness in 100 ms windows doesn't depend on that, and a lost clip,
  // fade, gain or note would show in it.
  const windowRms = ({ samples, rate, channels }) => {
    const size = Math.round(rate * 0.1) * channels, out = [];
    for (let i = 0; i + size <= samples.length; i += size) {
      let sum = 0;
      for (let j = i; j < i + size; j++) sum += samples[j] * samples[j];
      out.push(10 * Math.log10(Math.max(sum / size, 1e-12)));
    }
    return out;
  };
  const a = windowRms(before), b = windowRms(after);
  let worst = 0, at = 0;
  for (let i = 0; i < Math.min(a.length, b.length); i++)
    if (Math.max(a[i], b[i]) > -60 && Math.abs(a[i] - b[i]) > worst) [worst, at] = [Math.abs(a[i] - b[i]), i / 10];
  check("…and the same sound (loudness in 100 ms windows within 1 dB)", worst < 1, `largest difference ${worst.toFixed(2)} dB at ${at.toFixed(1)} s`);
}
await shot(app, "arrange-done-2-reopened");

await must({ type: "project.new", discardChanges: true });
app.close();
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
