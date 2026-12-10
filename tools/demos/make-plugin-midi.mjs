// Writes the demo melodies (songs.mjs, public domain) as MIDI files with lyric events, for the
// Label Vocal plugin: drop one on its window (or Import MIDI...) in any DAW, set the DAW's tempo,
// and press play. The files carry their tempo too, for DAWs that read it.
//
//   node tools/demos/make-plugin-midi.mjs <output folder>
//
// Writes one file per song; the name says its tempo and, for English lyrics, "English" (set the
// plugin's lyrics to English for those).
import fs from "node:fs";
import path from "node:path";
import { sakuraMelody, grace, scarborough, auldLangSyne, furusato, haruGaKita } from "./songs.mjs";
import { midiFile } from "./midi.mjs";

const out = process.argv[2];
if (!out) {
  console.error("usage: node tools/demos/make-plugin-midi.mjs <output folder>");
  process.exit(2);
}

fs.mkdirSync(out, { recursive: true });
// [file name, melody, bpm, beats per bar, first beat]: Sakura starts after a bar of count-in; the
// other melodies start with their own rest.
const files = [
  ["Sakura (72 bpm).mid", sakuraMelody, 72, 4, 4],
  ["Amazing Grace (76 bpm, English).mid", grace, 76, 3, 0],
  ["Scarborough Fair (120 bpm, English).mid", scarborough, 120, 3, 0],
  ["Auld Lang Syne (80 bpm, English).mid", auldLangSyne, 80, 4, 0],
  ["Furusato (80 bpm).mid", furusato, 80, 3, 0],
  ["Haru ga Kita (120 bpm).mid", haruGaKita, 120, 4, 0],
];
for (const [name, melody, bpm, beatsPerBar, startBeat] of files) {
  fs.writeFileSync(path.join(out, name), midiFile(melody, bpm, beatsPerBar, startBeat));
  console.log(path.join(out, name));
}
