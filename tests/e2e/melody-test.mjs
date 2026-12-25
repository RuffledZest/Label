// Melody to Instrument Track / to Vocal Track: a sung line in an audio clip becomes notes on a new
// track, the clip is muted, and undo takes it all back; a clip with no tune says so.
// Usage: node melody-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "melody");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 20000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const press = async (x, y, button = "left") => {
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button, buttons: button === "right" ? 2 : 1, clickCount: 1 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button, buttons: 0, clickCount: 1 });
};

/** A (57) for 0.5 s, C (60) for 0.5 s legato, 0.2 s of silence, E (64) for 0.6 s; 48 kHz mono. */
function writeSung(file) {
  const rate = 48000;
  const line = [[57, 0.5], [60, 0.5], [0, 0.2], [64, 0.6]];
  const samples = [];
  let phase = 0;
  line.forEach(([midi, seconds], k) => {
    const n = Math.round(seconds * rate);
    const hz = 440 * 2 ** ((midi - 69) / 12);
    // 10 ms fades where singing starts or stops (not between the legato notes).
    const fadeIn = k === 0 || !line[k - 1][0], fadeOut = k === line.length - 1 || !line[k + 1][0];
    for (let i = 0; i < n; i++) {
      if (!midi) { samples.push(0); continue; }
      phase += (2 * Math.PI * hz) / rate;
      let v = 0;
      for (let h = 1; h * hz < 5000; h++) v += Math.sin(h * phase) / h;
      let level = 0.25;
      if (fadeIn) level *= Math.min(1, i / (0.01 * rate));
      if (fadeOut) level *= Math.min(1, (n - i) / (0.01 * rate));
      samples.push(level * v);
    }
  });
  const buf = Buffer.alloc(44 + samples.length * 2);
  buf.write("RIFF", 0); buf.writeUInt32LE(36 + samples.length * 2, 4); buf.write("WAVE", 8);
  buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(1, 22);
  buf.writeUInt32LE(rate, 24); buf.writeUInt32LE(rate * 2, 28); buf.writeUInt16LE(2, 32); buf.writeUInt16LE(16, 34);
  buf.write("data", 36); buf.writeUInt32LE(samples.length * 2, 40);
  samples.forEach((s, i) => buf.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(s * 32767))), 44 + i * 2));
  fs.writeFileSync(file, buf);
  return file;
}


fs.rmSync(scratch, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const imported = await app.send({ type: "project.import", paths: [writeSung(path.join(scratch, "Hum.wav"))], start: 1 });
const id = imported.clipIds[0];
await waitFor(() => app.evaluate(`!!document.querySelector('[data-clip-id="${id}"]')`));

const choose = async (name, clip = id) => {
  const c = await box(`document.querySelector('[data-clip-id="${clip}"]')`);
  await press(c.left + 30, c.top + c.height / 2, "right");
  const item = `[...document.querySelectorAll("[role^=menuitem]")].find((b) => b.textContent.trim() === "${name}")`;
  const there = await waitFor(() => app.evaluate(`!!${item}`), 4000);
  await sleep(200);
  if (name.includes("Instrument")) await shot(app, "melody-menu");
  if (there) await app.evaluate(`${item}.click()`);
  return there;
};
const shown = (text) => waitFor(() => app.evaluate(`document.body.textContent.includes(${JSON.stringify(text)})`), 4000);
const line = (track) => (track.clips[0]?.notes ?? []).map((n) => `${n.pitch}@${n.start.toFixed(1)}+${n.length.toFixed(1)}`).join(" ");

check("an audio clip's menu offers an instrument track", await choose("Melody to Instrument Track"));
check("it adds one below", await waitFor(async () => (await state()).tracks.length === 2));
let s = await state();
// In beats at 120 BPM from the clip's start: A 0-0.5 s, C 0.5-1 s, E 1.2-1.8 s.
check("with the notes that were sung", line(s.tracks[1]) === "57@0.0+1.0 60@1.0+1.0 64@2.4+1.2", line(s.tracks[1]));
check("an instrument plays them", s.tracks[1].kind === "instrument" && s.tracks[1].plugins.length === 1 && s.tracks[1].name === "Hum", s.tracks[1].name);
check("where the clip is", Math.abs(s.tracks[1].clips[0].start - 1) < 0.01);
check("the clip is muted, not removed", s.tracks[0].clips[0].muted === true);
check("the window says so", await shown("3 notes from Hum are on a new track. The clip is muted."));
await shot(app, "melody-notes");
await app.send({ type: "edit.undo" });
s = await state();
check("one undo takes it all back", s.tracks.length === 1 && !s.tracks[0].clips[0].muted && s.redoName === "Turn into Notes", s.redoName);

check("the menu offers a vocal track", await choose("Melody to Vocal Track"));
check("it adds one", await waitFor(async () => (await state()).tracks.length === 2));
s = await state();
check("a vocal track with the same notes", s.tracks[1].kind === "vocal" && line(s.tracks[1]).startsWith("57@0.0"), line(s.tracks[1]));
await app.send({ type: "edit.undo" });

// ---- A beat becomes drums ------------------------------------------------------------------
// At 120 BPM: a kick, a hi-hat, a snare and a softer hi-hat, a beat apart. Made from a falling low
// sine, bright noise, and a tone with noise.
{
  const rate = 48000, total = rate * 2.2, out = new Float64Array(total);
  let seed = 1, last = 0;
  const noise = () => ((seed = (seed * 48271) % 2147483647) / 2147483647) * 2 - 1;
  const add = (at, seconds, sound) => { for (let i = 0; i < seconds * rate; i++) out[Math.round(at * rate) + i] += sound(i / rate); };
  const hiss = (s, tau) => { const x = noise(), v = x - last; last = x; return v * Math.exp(-s / tau); };
  const hat = (level) => (s) => level * hiss(s, 0.03);
  let phase = 0;
  add(0, 0.4, (s) => 0.8 * Math.sin((phase += (2 * Math.PI * (50 + 60 * Math.exp(-s / 0.02))) / rate)) * Math.exp(-s / 0.12));
  add(0.5, 0.2, hat(0.2));
  add(1, 0.3, (s) => 0.4 * Math.sin(2 * Math.PI * 190 * s) * Math.exp(-s / 0.07) + 0.25 * noise() * Math.exp(-s / 0.1));
  add(1.5, 0.2, hat(0.05));
  const file = path.join(scratch, "Beatbox.wav"), b = Buffer.alloc(44 + total * 2);
  b.write("RIFF", 0); b.writeUInt32LE(36 + total * 2, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22);
  b.writeUInt32LE(rate, 24); b.writeUInt32LE(rate * 2, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(total * 2, 40);
  out.forEach((v, i) => b.writeInt16LE(Math.round(Math.max(-1, Math.min(1, v)) * 32767), 44 + i * 2));
  fs.writeFileSync(file, b);
  const beat = await app.send({ type: "project.import", paths: [file], start: 4 });
  await waitFor(() => app.evaluate(`!!document.querySelector('[data-clip-id="${beat.clipIds[0]}"]')`));
  const before = (await state()).tracks.length;
  check("an audio clip's menu offers a drum track", await choose("Beat to Drum Track", beat.clipIds[0]));
  check("it adds one", await waitFor(async () => (await state()).tracks.length === before + 1));
  s = await state();
  const drums = s.tracks.find((t) => t.kind === "instrument");
  const hits = drums?.clips[0]?.notes ?? [];
  check("a kick, a hi-hat, a snare and a hi-hat, on their beats", hits.map((n) => `${n.pitch}@${n.start.toFixed(1)}`).join(" ") === "36@0.0 42@1.0 38@2.0 42@3.0", line(drums));
  check("the softer one is a softer note", hits[1]?.velocity === 127 && Math.abs(hits[3]?.velocity - 64) < 8, JSON.stringify(hits.map((n) => n.velocity)));
  check("the drum sampler plays them", drums?.plugins.length === 1 && /drum/i.test(JSON.stringify(drums.plugins[0])), drums?.plugins[0]?.name);
  await sleep(300);
  await shot(app, "beat-notes");
  await app.send({ type: "edit.undo" });
  check("one undo takes it back", (await state()).tracks.length === before);
  await app.send({ type: "edit.undo" });
}

// Noise has no tune: nothing is added.
const noise = path.join(scratch, "Noise.wav"), n = 48000, b = Buffer.alloc(44 + n * 2);
b.write("RIFF", 0); b.writeUInt32LE(36 + n * 2, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22);
b.writeUInt32LE(48000, 24); b.writeUInt32LE(96000, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(n * 2, 40);
for (let i = 0, x = 1; i < n; i++) { x = (x * 48271) % 2147483647; b.writeInt16LE(Math.round((x / 2147483647 - 0.5) * 16000), 44 + i * 2); }
fs.writeFileSync(noise, b);
const other = await app.send({ type: "project.import", paths: [noise], start: 4 });
const none = await app.send({ type: "clip.toNotes", id: other.clipIds[0] });
check("a clip with no tune says so", !none.ok && none.error.includes("heard no melody"), none.error);
check("and nothing is added or muted", (await state()).tracks.every((t) => t.kind === "audio" && t.clips.every((c) => !c.muted)));
await app.send({ type: "project.new", discardChanges: true });
app.close();
