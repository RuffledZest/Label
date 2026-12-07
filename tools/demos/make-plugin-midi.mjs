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
import { midiFile } from "./midi.mjs";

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
