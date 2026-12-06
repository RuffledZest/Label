// Writes the demo melodies (songs.mjs, public domain) as MIDI files with lyric events, for the
// Label Vocal plugin: drop one on its window (or Import MIDI...) in any DAW, set the DAW's tempo,
// and press play. The files carry their tempo too, for DAWs that read it.
//
//   node tools/demos/make-plugin-midi.mjs <output folder>
//
// Writes "Sakura (72 bpm).mid" (Japanese lyrics) and "Amazing Grace (76 bpm, English).mid".
import fs from "node:fs";
import path from "node:path";
import { sakuraMelody, grace } from "./songs.mjs";

const ticksPerBeat = 480;

function varLength(n) {
  const bytes = [n & 0x7f];
  while ((n >>= 7) > 0) bytes.unshift((n & 0x7f) | 0x80);
  return bytes;
}

/** A type 0 MIDI file: tempo, time signature, then each note with its lyric (UTF-8). */
function midiFile(melody, bpm, beatsPerBar, startBeat) {
  const events = []; // [tick, bytes]
  const usPerBeat = Math.round(60_000_000 / bpm);
  events.push([0, [0xff, 0x51, 3, (usPerBeat >> 16) & 0xff, (usPerBeat >> 8) & 0xff, usPerBeat & 0xff]]);
  events.push([0, [0xff, 0x58, 4, beatsPerBar, 2, 24, 8]]);

  let beat = startBeat;
  for (const [pitch, beats, lyric] of melody) {
    if (pitch !== null) {
      const on = Math.round(beat * ticksPerBeat), off = Math.round((beat + beats) * ticksPerBeat);
      const text = [...Buffer.from(lyric, "utf8")];
      events.push([on, [0xff, 0x05, ...varLength(text.length), ...text]]);
      events.push([on, [0x90, pitch, 100]]);
      events.push([off, [0x80, pitch, 0]]);
    }
    beat += beats;
  }

  // Note-offs before note-ons at the same tick, lyrics before their notes.
  const order = (b) => (b[0] === 0x80 ? 0 : b[0] === 0xff ? 1 : 2);
  events.sort((a, b) => a[0] - b[0] || order(a[1]) - order(b[1]));

  const track = [];
  let at = 0;
  for (const [tick, bytes] of events) {
    track.push(...varLength(tick - at), ...bytes);
    at = tick;
  }
  track.push(0, 0xff, 0x2f, 0);

  const header = [0x4d, 0x54, 0x68, 0x64, 0, 0, 0, 6, 0, 0, 0, 1, (ticksPerBeat >> 8) & 0xff, ticksPerBeat & 0xff];
  const length = track.length;
  const chunk = [0x4d, 0x54, 0x72, 0x6b, (length >>> 24) & 0xff, (length >>> 16) & 0xff, (length >>> 8) & 0xff, length & 0xff];
  return Buffer.from([...header, ...chunk, ...track]);
}

const out = process.argv[2];
if (!out) {
  console.error("usage: node tools/demos/make-plugin-midi.mjs <output folder>");
  process.exit(2);
}

fs.mkdirSync(out, { recursive: true });
// Sakura starts after a bar of count-in; Amazing Grace's melody starts with its own rest.
const files = [
  ["Sakura (72 bpm).mid", midiFile(sakuraMelody, 72, 4, 4)],
  ["Amazing Grace (76 bpm, English).mid", midiFile(grace, 76, 3, 0)],
];
for (const [name, bytes] of files) {
  fs.writeFileSync(path.join(out, name), bytes);
  console.log(path.join(out, name));
}
