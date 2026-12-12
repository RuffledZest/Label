// Vocal Pro's done-when (docs/plan-vocal-pro.md, step 9): a song imported from an OpenUtau file
// (USTX) with a Japanese and an English voice and a tempo change; one sound fixed by hand; a line
// of the verse rewritten from the Lyric sheet's command; exported; saved and reopened with all of
// it. It prints how long the import took to sing and the export took (measurements for the plan).
// The voices are the synthetic test voicebanks (Japanese, and English recorded the ARPAsing way),
// copied beside the file under the names the file gives its singers. Label never ships voices.
// Usage: node vocal-pro-test.mjs   (app running with the DevTools port; test voicebanks in .work/voice)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const folder = path.join(scratch, "vocal-pro");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 60000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(250); }
  return false;
};
const near = (a, b, e = 1e-3) => Math.abs(a - b) < e;
const byName = (s, n) => s.tracks.find((t) => t.name === n);
const allRendered = (s) => s.tracks.filter((t) => t.kind === "vocal").every((t) => t.vocal.phrases > 0 && t.vocal.rendered === t.vocal.phrases);

fs.rmSync(folder, { recursive: true, force: true });
fs.mkdirSync(folder, { recursive: true });
fs.cpSync(path.join(scratch, "voice", "Label Test Voice"), path.join(folder, "Label Test Voice"), { recursive: true });
fs.cpSync(path.join(scratch, "voice", "Label Test Voice EN"), path.join(folder, "Label Test Voice EN"), { recursive: true });

// ---- The song: さくら さくら (Japanese), then "sing a song now" (English) after a tempo change ----
// 480 ticks a quarter note; 100 BPM, then 130 from bar 3 (tick 3840).
const ja = ["さ", "く", "ら", "さ", "く", "ら"].map((lyric, i) =>
  `  - {position: ${i * 480}, duration: 480, tone: ${[69, 69, 71, 69, 69, 71][i]}, lyric: ${lyric}}`).join("\n");
const en = ["sing", "a", "song", "now"].map((lyric, i) =>
  `  - {position: ${i * 480}, duration: ${i === 3 ? 960 : 480}, tone: ${[64, 62, 64, 67][i]}, lyric: ${lyric}}`).join("\n");
const ustx = path.join(folder, "Duet.ustx");
fs.writeFileSync(ustx, `name: Duet
ustx_version: '0.6'
resolution: 480
time_signatures:
- {bar_position: 0, beat_per_bar: 4, beat_unit: 4}
tempos:
- {position: 0, bpm: 100}
- {position: 3840, bpm: 130}
tracks:
- {singer: Label Test Voice, phonemizer: OpenUtau.Plugin.Builtin.JapaneseCVPhonemizer, track_name: Sakura}
- {singer: Label Test Voice EN, phonemizer: OpenUtau.Plugin.Builtin.ArpasingPhonemizer, track_name: Sing}
voice_parts:
- name: Verse
  track_no: 0
  position: 0
  notes:
${ja}
- name: Answer
  track_no: 1
  position: 3840
  notes:
${en}
`);

await app.send({ type: "project.new", discardChanges: true });
const started = Date.now();
const imported = await app.send({ type: "project.import", paths: [ustx] });
check("the USTX imports: two vocal tracks", imported.ok && imported.trackIds?.length === 2 && !(imported.warnings ?? []).length, JSON.stringify(imported));
let s = await state();
const sakura = byName(s, "Sakura"), sing = byName(s, "Sing");
check("each with the voice it names", sakura?.vocal.voice?.name === "Label Test Voice" && sing?.vocal.voice?.name === "Label Test Voice EN",
  `${sakura?.vocal.voice?.name} / ${sing?.vocal.voice?.name}`);
check("Japanese and English", sakura?.vocal.language === "ja" && sing?.vocal.language === "en", `${sakura?.vocal.language} / ${sing?.vocal.language}`);
check("the tempo change at bar 3", s.tempos.length === 2 && near(s.tempos[1].beat, 8) && near(s.tempos[1].bpm, 130), JSON.stringify(s.tempos));
check("both sing, with nothing missing", await waitFor(async () => {
  const now = await state();
  return allRendered(now) && now.tracks.every((t) => t.kind !== "vocal" || t.vocal.missing.length === 0);
}, 120000), JSON.stringify((await state()).tracks.map((t) => [t.name, t.vocal?.rendered, t.vocal?.phrases, t.vocal?.missing])));
const singSeconds = (Date.now() - started) / 1000;
s = await state();
// The English answer starts at bar 3: 8 beats at 100 BPM = 4.8 s.
check("the English part starts at bar 3, after the tempo change", near(byName(s, "Sing").clips[0].start, 4.8), String(byName(s, "Sing").clips[0].start));
check("and sings English sounds", (byName(s, "Sing").vocal.phonemes[byName(s, "Sing").clips[0].id] ?? []).some((p) => p?.alias?.includes(" ")),
  JSON.stringify(byName(s, "Sing").vocal.phonemes[byName(s, "Sing").clips[0].id]?.map((p) => p?.alias)));

// ---- A sound fixed by hand: the second さ sung with し's sound ------------------------------------
const clipId = byName(s, "Sakura").clips[0].id;
const notes = byName(s, "Sakura").clips[0].notes;
await app.send({ type: "clip.setNotes", id: clipId, action: "Notes",
  notes: notes.map((n, i) => (i === 3 ? { ...n, sounds: [{ sound: "し" }], soundsFor: "さ" } : n)) });
check("the hand-picked sound is sung", await waitFor(async () => {
  const now = await state();
  return allRendered(now) && byName(now, "Sakura").vocal.phonemes[clipId]?.[3]?.alias === "し";
}), JSON.stringify(byName(await state(), "Sakura").vocal.phonemes[clipId]?.map((p) => p?.alias)));

// ---- A line of the verse rewritten: the first さくら becomes なにぬ --------------------------------------
const rewrite = await app.send({ type: "track.setLyricLine", trackId: byName(s, "Sakura").id,
  notes: [0, 1, 2].map((index) => ({ clipId, index })), text: "なにぬ" });
s = await state();
check("the line is rewritten, one undo step", rewrite.ok && byName(s, "Sakura").clips[0].notes.map((n) => n.lyric).join("") === "なにぬさくら",
  `${JSON.stringify(rewrite)} ${byName(s, "Sakura").clips[0].notes.map((n) => n.lyric).join("")}`);
check("the hand-fixed sound is still there", byName(s, "Sakura").clips[0].notes[3].sounds?.[0]?.sound === "し");
check("and it all sings again", await waitFor(async () => allRendered(await state())));

// ---- Exported --------------------------------------------------------------------------------------
const wav = path.join(folder, "Duet.wav");
const exportStarted = Date.now();
const exported = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: wav });
const exportSeconds = (Date.now() - exportStarted) / 1000;
const file = exported.files?.[0];
check("the song exports", exported.ok && fs.existsSync(wav) && fs.statSync(wav).size > 48000 * 3 * 2 * 7, JSON.stringify(exported));
check("and isn't silent", Number.isFinite(file?.lufs) && file.lufs > -40, JSON.stringify(file));

// ---- Saved and reopened ------------------------------------------------------------------------------
const songPath = path.join(folder, "Duet.label");
check("Save As works", (await app.send({ type: "project.saveAs", path: songPath })).ok);
check("the song reopens", (await app.send({ type: "project.open", path: songPath, discardChanges: true })).ok);
s = await state();
check("with its tempo map, voices, languages, rewritten line and hand-fixed sound",
  s.tempos.length === 2 && byName(s, "Sing")?.vocal.language === "en" && byName(s, "Sing")?.vocal.voice?.name === "Label Test Voice EN"
  && byName(s, "Sakura")?.clips[0].notes.map((n) => n.lyric).join("") === "なにぬさくら" && byName(s, "Sakura")?.clips[0].notes[3].sounds?.[0]?.sound === "し",
  JSON.stringify({ tempos: s.tempos, tracks: s.tracks.map((t) => [t.name, t.vocal?.language, t.vocal?.voice?.name]) }));

console.log(`MEASURE  import to sung: ${singSeconds.toFixed(1)} s; export: ${exportSeconds.toFixed(1)} s (${file?.lufs} LUFS)`);
await app.send({ type: "project.new", discardChanges: true });
app.close();
