// Builds Label's demo songs with a real voicebank, through the same commands the UI sends:
//   "Sakura Sakura" (Japanese traditional) and "Amazing Grace" (John Newton, 1779; tune "New
//   Britain"), both in the public domain, each with drums, bass, keys, pad and a sung part tuned
//   in the Vocal Editor's terms (auto pitch, vibrato, volume/breath/tension curves, pitch scoops).
// Saves each as a .label song and exports a 24-bit WAV next to it.
//
// Usage (Label running with the DevTools port, see tests/e2e/README.md):
//   node tools/demos/make-demo-songs.mjs <voicebank folder> <output folder>
// Label never ships voices: pass the folder of a voicebank you have (e.g. Kasane Teto).
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "../../tests/e2e/cdp.mjs";

const [voice, outDir] = process.argv.slice(2);
if (!voice || !outDir) {
  console.error("Usage: node tools/demos/make-demo-songs.mjs <voicebank folder> <output folder>");
  process.exit(2);
}
fs.mkdirSync(outDir, { recursive: true });
const app = await connect();
const must = async (command) => {
  const reply = await app.send(command);
  if (!reply.ok) throw new Error(`${command.type}: ${reply.error}`);
  return reply;
};
const state = async () => (await app.send({ type: "project.state" })).state;

// ---- Drums: generated one-bar loops (Label has no drum instrument yet) -----------------------
const rate = 48000;
let seed = 7;
const noise = () => ((seed = (seed * 1103515245 + 12345) % 2147483648) / 1073741824 - 1);
function writeWav(file, samples) {
  const data = Buffer.alloc(samples.length * 2);
  samples.forEach((v, i) => data.writeInt16LE(Math.round(Math.max(-1, Math.min(1, v)) * 32767), i * 2));
  const h = Buffer.alloc(44);
  h.write("RIFF", 0); h.writeUInt32LE(36 + data.length, 4); h.write("WAVE", 8); h.write("fmt ", 12);
  h.writeUInt32LE(16, 16); h.writeUInt16LE(1, 20); h.writeUInt16LE(1, 22); h.writeUInt32LE(rate, 24);
  h.writeUInt32LE(rate * 2, 28); h.writeUInt16LE(2, 32); h.writeUInt16LE(16, 34); h.write("data", 36); h.writeUInt32LE(data.length, 40);
  fs.writeFileSync(file, Buffer.concat([h, data]));
}
const sounds = {
  kick: (t) => 0.9 * Math.sin(2 * Math.PI * (48 * t + 55 * (1 - Math.exp(-t * 28)))) * Math.exp(-t * 7),
  rim: (t) => (0.35 * noise() * Math.exp(-t * 60) + 0.3 * Math.sin(2 * Math.PI * 820 * t) * Math.exp(-t * 45)),
  snare: (t) => (0.4 * noise() + 0.25 * Math.sin(2 * Math.PI * 185 * t)) * Math.exp(-t * 16),
  shaker: (() => { let last = 0; return (t) => { const n = noise(); const hp = n - last; last = n; return 0.16 * hp * Math.exp(-t * 45) * Math.min(1, t * 400); }; })(),
};
/** One bar of `beats` beats at `bpm`: [beat, sound, gain] hits. */
function loop(file, bpm, beats, hits) {
  const beat = 60 / bpm;
  const out = new Float64Array(Math.round(beats * beat * rate));
  for (const [at, sound, gain] of hits) {
    const start = Math.round(at * beat * rate);
    for (let i = 0; start + i < out.length && i < 0.5 * rate; i++) out[start + i] += gain * sounds[sound](i / rate);
  }
  writeWav(file, [...out]);
}

// ---- A song ----------------------------------------------------------------------------------
/** notes: [pitch, beats, lyric] in order (pitch null = rest). Returns timed notes in beats. */
function lay(sequence, from) {
  let at = from;
  const notes = [];
  for (const [pitch, beats, lyric] of sequence) {
    if (pitch !== null) notes.push({ pitch, start: at, length: beats, velocity: 100, lyric });
    at += beats;
  }
  return notes;
}

/** Phrases: runs of notes without a gap. */
function phrasesOf(notes) {
  const phrases = [];
  for (const n of notes) {
    const current = phrases[phrases.length - 1];
    if (current && Math.abs(current[current.length - 1].start + current[current.length - 1].length - n.start) < 1e-6) current.push(n);
    else phrases.push([n]);
  }
  return phrases;
}

/** How a singer shapes each phrase: swell in and out, a little air at the start, more tension on
    the highest note, a scoop up into the first note, more vibrato on the last long one. */
function shape(notes) {
  const volume = [], breath = [], tension = [], pitch = [];
  for (const phrase of phrasesOf(notes)) {
    const start = phrase[0].start;
    const end = phrase[phrase.length - 1].start + phrase[phrase.length - 1].length;
    const length = end - start;
    volume.push([start, -5], [start + length * 0.15, -1], [start + length * 0.6, 1], [end - 0.2, -1], [end, -6]);
    breath.push([start - 0.1, 0.35], [start + 0.6, 0.1], [end - 0.6, 0.1], [end, 0.3]);
    const top = phrase.reduce((a, b) => (b.pitch > a.pitch ? b : a));
    tension.push([top.start - 0.3, 0], [top.start, 0.25], [top.start + top.length, 0.25], [top.start + top.length + 0.3, 0]);
    pitch.push([start, -70], [start + 0.22, 0], [start + 0.3, 0]);
    const last = phrase[phrase.length - 1];
    if (last.length >= 2) Object.assign(last, { vibratoDepth: 0.32, vibratoRate: 5.4, vibratoDelay: 0.35 });
  }
  const flat = (points) => points.sort((a, b) => a[0] - b[0]).flat();
  return { volume: flat(volume), breath: flat(breath), tension: flat(tension), pitch: flat(pitch) };
}

async function makeSong(song) {
  await must({ type: "project.new", discardChanges: true });
  await must({ type: "tempo.set", bpm: song.bpm });
  await must({ type: "timeSignature.set", numerator: song.beatsPerBar, denominator: 4 });
  const beat = 60 / song.bpm;
  const bar = song.beatsPerBar * beat;
  const media = path.join(outDir, `${song.name} media`);
  fs.mkdirSync(media, { recursive: true });

  // Drums: one loop per pattern, a clip per bar.
  for (const [name, hits] of Object.entries(song.drums)) {
    const file = path.join(media, `${name}.wav`);
    loop(file, song.bpm, song.beatsPerBar, hits);
    const first = await must({ type: "project.import", paths: [file], start: song.drumsFrom * bar });
    const track = (await state()).tracks.find((t) => t.clips.some((c) => c.id === first.clipIds[0]));
    for (let b = song.drumsFrom + 1; b < song.bars; b++) await must({ type: "project.import", paths: [file], start: b * bar, trackId: track.id });
    await must({ type: "track.rename", id: track.id, name });
    await must({ type: "track.setVolume", id: track.id, db: song.drumLevels[name] });
  }

  // Instruments from the chord chart: one chord per bar.
  const chordNotes = { Am: [57, 60, 64], Em: [52, 55, 59], F: [53, 57, 60], Dm: [50, 53, 57], E: [52, 56, 59],
                       G: [55, 59, 62], C: [48, 52, 55], D: [50, 54, 57], D7: [50, 54, 60] };
  const roots = { Am: 45, Em: 40, F: 41, Dm: 38, E: 40, G: 43, C: 36, D: 38, D7: 38 };
  const bars = song.chords.length;
  const beats = bars * song.beatsPerBar;
  const pad = [], keys = [], bass = [];
  song.chords.forEach((chord, b) => {
    const at = b * song.beatsPerBar;
    for (const p of chordNotes[chord]) pad.push({ pitch: p, start: at, length: song.beatsPerBar - 0.05, velocity: 96 });
    // Keys: a broken chord, up then down, an octave over the pad.
    const arp = [...chordNotes[chord], chordNotes[chord][0] + 12, chordNotes[chord][2], chordNotes[chord][1]].map((p) => p + 12);
    for (let i = 0; i < song.beatsPerBar * 2; i++) keys.push({ pitch: arp[i % arp.length], start: at + i * 0.5, length: 0.45, velocity: i % 2 ? 88 : 104 });
    // Bass: the root on the bar's first beat and the fifth before the next bar.
    bass.push({ pitch: roots[chord], start: at, length: song.beatsPerBar - 1.05, velocity: 100 });
    bass.push({ pitch: roots[chord] + 7, start: at + song.beatsPerBar - 1, length: 0.9, velocity: 85 });
  });
  for (const [preset, notes, db, name] of [["pad", pad, 3, "Pad"], ["keys", keys, 4, "Keys"], ["bass", bass, 3, "Bass"]]) {
    const t = await must({ type: "track.add", kind: "instrument", preset });
    const c = await must({ type: "clip.addMidi", trackId: t.id, start: 0, length: beats * beat });
    await must({ type: "clip.setNotes", id: c.id, notes });
    await must({ type: "track.rename", id: t.id, name });
    await must({ type: "track.setVolume", id: t.id, db });
  }
  const keysTrack = (await state()).tracks.find((t) => t.name === "Keys");

  // The singer.
  const vocal = await must({ type: "track.add", kind: "vocal" });
  await must({ type: "vocal.setVoice", trackId: vocal.id, path: voice });
  await must({ type: "vocal.setLanguage", trackId: vocal.id, language: song.language });
  await must({ type: "vocal.setExpression", trackId: vocal.id, strength: 1.25 });
  await must({ type: "track.rename", id: vocal.id, name: "Teto" });
  await must({ type: "track.setVolume", id: vocal.id, db: -3 });
  const clip = await must({ type: "clip.addMidi", trackId: vocal.id, start: 0, length: beats * beat });
  const melody = lay(song.melody, song.melodyFrom);
  const curves = shape(melody);
  await must({ type: "clip.setNotes", id: clip.id, notes: melody });
  for (const [param, points] of Object.entries(curves)) await must({ type: "clip.setCurve", id: clip.id, param, points });

  // A shared reverb for the voice and keys; the master gets Label's limiter.
  const send = await must({ type: "send.add", trackId: vocal.id, newBus: true, effect: "reverb", db: -9 });
  await must({ type: "send.add", trackId: keysTrack.id, busId: send.busId, db: -12 });
  await must({ type: "plugin.add", target: "master", effect: "limiter" });

  // Wait for the voice to render, then save and export.
  for (let i = 0; i < 600; i++) {
    const v = (await state()).tracks.find((t) => t.kind === "vocal").vocal;
    if (v.phrases > 0 && v.rendered === v.phrases) break;
    await sleep(200);
  }
  const v = (await state()).tracks.find((t) => t.kind === "vocal").vocal;
  const songPath = path.join(outDir, `${song.name}.label`);
  fs.rmSync(songPath, { recursive: true, force: true });
  await must({ type: "project.saveAs", path: songPath });
  const wav = path.join(outDir, `${song.name}.wav`);
  await must({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: wav });
  fs.rmSync(media, { recursive: true, force: true }); // the song keeps its own copies
  console.log(`${song.name}: ${melody.length} notes, ${v.phrases} phrases, missing lyrics: ${v.missing.join(" ") || "none"}`);
  console.log(`  ${wav}`);
}

// ---- Sakura Sakura: 72 BPM, 4/4, Miyako-bushi scale on A ----------------------------------------
const A4 = 69, B4 = 71, C5 = 72, E4 = 64, F4 = 65, C4 = 60, B3 = 59;
const sakuraLines = [
  [[A4, 1, "さ"], [A4, 1, "く"], [B4, 2, "ら"], [A4, 1, "さ"], [A4, 1, "く"], [B4, 2, "ら"]],
  [[A4, 1, "や"], [B4, 1, "よ"], [C5, 1, "い"], [B4, 1, "の"], [A4, 1, "そ"], [B4, 0.5, "ら"], [A4, 0.5, "+"], [F4, 2, "は"]],
  [[E4, 1, "み"], [C4, 1, "わ"], [E4, 1, "た"], [F4, 1, "す"], [E4, 1, "か"], [E4, 0.5, "ぎ"], [C4, 0.5, "+"], [B3, 2, "り"]],
  [[A4, 1, "か"], [B4, 1, "す"], [C5, 1, "み"], [B4, 1, "か"], [A4, 1, "く"], [B4, 0.5, "も"], [A4, 0.5, "+"], [F4, 2, "か"]],
  [[E4, 1, "に"], [C4, 1, "お"], [E4, 1, "い"], [F4, 1, "ぞ"], [E4, 1, "い"], [E4, 0.5, "ず"], [C4, 0.5, "+"], [B3, 2, "る"]],
  [[A4, 1, "い"], [A4, 1, "ざ"], [B4, 2, "や"], [A4, 1, "い"], [A4, 1, "ざ"], [B4, 2, "や"]],
  [[E4, 1, "み"], [F4, 1, "に"], [B4, 0.5, "ゆ"], [A4, 0.5, "+"], [F4, 1, "か"], [E4, 4, "ん"]],
];
// Each line ends a beat early: room to breathe before the next.
const sakuraMelody = sakuraLines.flatMap((line) => {
  const last = line[line.length - 1];
  return [...line.slice(0, -1), [last[0], last[1] - 0.5, last[2]], [null, 0.5]];
});
await makeSong({
  name: "Sakura (Teto)",
  language: "ja",
  bpm: 72,
  beatsPerBar: 4,
  bars: 17,
  drumsFrom: 2,
  melodyFrom: 8, // after a two-bar intro
  // Intro, then two bars per line, then an outro bar.
  chords: ["Am", "E", "Am", "Em", "Am", "F", "Am", "Em", "Am", "F", "Am", "Em", "Am", "Em", "Dm", "E", "Am"],
  drums: {
    Kick: [[0, "kick", 0.9], [2.5, "kick", 0.5]],
    Rim: [[1, "rim", 0.8], [3, "rim", 0.8]],
    Shaker: [0, 0.5, 1, 1.5, 2, 2.5, 3, 3.5].map((b, i) => [b, "shaker", i % 2 ? 0.6 : 1]),
  },
  drumLevels: { Kick: -1, Rim: -7, Shaker: -6 },
  melody: sakuraMelody,
});

// ---- Amazing Grace: 76 BPM, 3/4, G major, sung in English ---------------------------------------
const D4 = 62, G4 = 67, A4g = 69, B4g = 71, D5 = 74;
const grace = [
  [null, 5], // an intro bar and two beats; "A-" is the pickup
  [D4, 1, "Amazing"], [G4, 2, "+"], [B4g, 0.5, "+"], [G4, 0.5, "+"], [B4g, 2, "grace"], [A4g, 1, "how"],
  [G4, 2, "sweet"], [E4, 1, "the"], [D4, 2, "sound"], [D4, 1, "that"],
  [G4, 2, "saved"], [B4g, 0.5, "a"], [G4, 0.5, "+"], [B4g, 2, "wretch"], [A4g, 1, "like"],
  [D5, 4, "me"], [null, 1], [B4g, 1, "I"],
  [D5, 2, "once"], [B4g, 0.5, "was"], [D5, 0.5, "+"], [B4g, 2, "lost"], [A4g, 1, "but"],
  [G4, 2, "now"], [E4, 1, "am"], [D4, 2, "found"], [D4, 1, "was"],
  [G4, 2, "blind"], [B4g, 0.5, "but"], [G4, 0.5, "+"], [B4g, 2, "now"], [A4g, 1, "I"],
  [G4, 6, "see"],
];
await makeSong({
  name: "Amazing Grace (Teto, English)",
  language: "en",
  bpm: 76,
  beatsPerBar: 3,
  bars: 19,
  drumsFrom: 1,
  melodyFrom: 0,
  // Bar 1 holds the pickup; "ma-zing" is bar 2, "me" bar 8, "see" bars 16-17.
  chords: ["G", "G", "G", "G", "C", "G", "G", "D", "D", "D7", "G", "G", "C", "G", "Em", "D", "G", "G", "G"],
  drums: {
    Kick: [[0, "kick", 0.85]],
    Snare: [[1, "rim", 0.5], [2, "rim", 0.5]],
    Shaker: [0, 0.5, 1, 1.5, 2, 2.5].map((b, i) => [b, "shaker", i % 2 ? 0.55 : 0.9]),
  },
  drumLevels: { Kick: -2, Snare: -8, Shaker: -7 },
  melody: grace,
});

app.close();
