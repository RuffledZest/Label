// Songs from other tools (Vocal Pro step 7): a UTAU song (UST), an OpenUtau song (USTX) and a MIDI
// file imported through File → Import (project.import with paths, as a drop does). The UST brings
// its tempo change and finds its voice; the import is one undo step; it sings. A USTX into a song
// that already has clips keeps the song's tempo and says so, and finds its singer by name. A MIDI
// file with a 6/8 signature gives a vocal track (lyrics), an instrument track and a Drums track
// (channel 10); exported again as MIDI (File → Export MIDI), it reads back the same. The voice
// is the synthetic test voicebank. Label never ships voices.
// Usage: node song-import-test.mjs   (app running with the DevTools port; test voicebank in .work/voice)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const testVoice = path.join(scratch, "voice", "Label Test Voice");
const folder = path.join(scratch, "song-import");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 30000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(200); }
  return false;
};
const near = (a, b, e = 1e-3) => Math.abs(a - b) < e;

fs.rmSync(folder, { recursive: true, force: true });
fs.mkdirSync(folder, { recursive: true });
// A copy of the test voice beside the files, named as the USTX's singer.
fs.cpSync(testVoice, path.join(folder, "Label Test Voice"), { recursive: true });

// ---- A UST: 120 BPM, then 60 from its last note (beat 3); a rest first; VCV-style lyrics -------------------------
// UST files are usually Shift-JIS; this one is UTF-8, which Label also reads.
const ust = path.join(folder, "Sakura.ust");
fs.writeFileSync(ust, [
  "[#VERSION]", "UST Version1.2",
  "[#SETTING]", "Tempo=120.00", "Tracks=1", "ProjectName=Sakura", `VoiceDir=${testVoice}`, "Tool1=wavtool.exe",
  "[#0000]", "Length=480", "Lyric=R", "NoteNum=60",
  "[#0001]", "Length=480", "Lyric=- さ", "NoteNum=64",
  "[#0002]", "Length=480", "Lyric=a く", "NoteNum=66",
  "[#0003]", "Length=960", "Lyric=u ら", "NoteNum=67", "Tempo=60",
  "[#TRACKEND]", ""].join("\r\n"));

await app.send({ type: "project.new", discardChanges: true });
const before = await state();
let r = await app.send({ type: "project.import", paths: [ust] });
check("a UST imports", r.ok && r.trackIds?.length === 1, JSON.stringify(r));
let s = await state();
const sakura = s.tracks.find((t) => t.name === "Sakura");
check("as a vocal track named after the song", sakura?.kind === "vocal", s.tracks.map((t) => `${t.name}/${t.kind}`).join());
check("singing with the voice it names", sakura?.vocal?.voice?.path?.replaceAll("\\", "/") === testVoice.replaceAll("\\", "/"), sakura?.vocal?.voice?.path);
check("the song takes its tempo change (beat 3 at 60 BPM)",
  s.tempos?.length === 2 && near(s.tempos[0].bpm, 120) && near(s.tempos[1].beat, 3) && near(s.tempos[1].bpm, 60), JSON.stringify(s.tempos));
const clip = sakura?.clips[0];
check("one clip from bar 1, its notes on their beats, the rest left out",
  clip && near(clip.start, 0) && JSON.stringify(clip.notes.map((n) => [n.start, n.length, n.pitch])) === JSON.stringify([[1, 1, 64], [2, 1, 66], [3, 2, 67]]),
  JSON.stringify(clip?.notes.map((n) => [n.start, n.length, n.pitch])));
check("VCV lyrics as Label sings them", clip?.notes.map((n) => n.lyric).join("") === "さくら", clip?.notes.map((n) => n.lyric).join());
// The last note ends at beat 5, so the clip runs to the end of bar 2 (beat 8): beat 3 is at 1.5 s
// (120 BPM), then 5 beats of 1 s.
check("the clip ends at the end of the last note's bar, on the tempo map", clip && near(clip.length, 6.5), String(clip?.length));
check("it sings", await waitFor(async () => {
  const v = (await state()).tracks.find((t) => t.name === "Sakura")?.vocal;
  return v && v.phrases > 0 && v.rendered === v.phrases && v.missing.length === 0;
}), JSON.stringify((await state()).tracks.find((t) => t.name === "Sakura")?.vocal));
check("the import is one undo step, named for the file", s.undoName === "Import Sakura.ust", s.undoName);
await app.send({ type: "edit.undo" });
s = await state();
check("one undo takes all of it back (track and tempo)", s.tracks.length === before.tracks.length && s.tempos.length === 1 && near(s.bpm, before.bpm),
  `${s.tracks.length} tracks, ${JSON.stringify(s.tempos)}`);
await app.send({ type: "edit.redo" });

// ---- A USTX into a song that already has clips -----------------------------------------------------
const ustx = path.join(folder, "Duet.ustx");
fs.writeFileSync(ustx, `name: Duet
ustx_version: '0.6'
resolution: 480
tempos:
- position: 0
  bpm: 90
tracks:
- singer: Label Test Voice
  phonemizer: OpenUtau.Plugin.Builtin.JapaneseCVPhonemizer
  track_name: Harmony
- singer: Someone Not Here
  phonemizer: OpenUtau.Plugin.Builtin.ArpasingPhonemizer
voice_parts:
- name: A
  track_no: 0
  position: 1920
  notes:
  - {position: 0, duration: 480, tone: 64, lyric: さ}
  - {position: 480, duration: 480, tone: 66, lyric: +~}
- name: B
  track_no: 1
  position: 0
  notes:
  - {position: 0, duration: 960, tone: 60, lyric: grace}
`);
r = await app.send({ type: "project.import", paths: [ustx] });
check("a USTX imports, a track per OpenUtau track", r.ok && r.trackIds?.length === 2, JSON.stringify(r));
s = await state();
check("the song keeps its own tempo", s.tempos.length === 2 && near(s.tempos[0].bpm, 120), JSON.stringify(s.tempos));
const warnings = (r.warnings ?? []).join(" | ");
check("and says the file's was different", warnings.includes("keeps its own tempo") && warnings.includes("90 BPM"), warnings);
check("a singer that isn't here is named in a warning", warnings.includes("Someone Not Here"), warnings);
const harmony = s.tracks.find((t) => t.name === "Harmony");
check("a singer found by name, beside the file", harmony?.vocal?.voice?.name === "Label Test Voice", JSON.stringify(harmony?.vocal?.voice));
// Bar 2 (beat 4) is 1.5 s + one beat at 60 BPM.
check("its part at bar 2 (beat 4), the extension kept",
  harmony && near(harmony.clips[0].start, 2.5) && harmony.clips[0].notes.map((n) => n.lyric).join() === "さ,+", JSON.stringify(harmony?.clips[0]));
const english = s.tracks.find((t) => t.name === "Vocal 2");
check("an ARPAsing track sings English", english?.vocal?.language === "en", JSON.stringify(english?.vocal?.language));

// ---- A MIDI file: 6/8, a lyric track, a bass, drums --------------------------------------------------
const vlq = (n) => { const out = [n & 0x7f]; while ((n >>= 7)) out.unshift((n & 0x7f) | 0x80); return out; };
const chunk = (type, bytes) => Buffer.concat([Buffer.from(type), Buffer.from([bytes.length >>> 24, (bytes.length >>> 16) & 255, (bytes.length >>> 8) & 255, bytes.length & 255]), Buffer.from(bytes)]);
const track = (events) => { // [delta, ...bytes]
  const bytes = [];
  for (const [delta, ...data] of events) bytes.push(...vlq(delta), ...data);
  bytes.push(0, 0xff, 0x2f, 0);
  return chunk("MTrk", bytes);
};
const text = (type, s) => { const b = [...Buffer.from(s, "utf8")]; return [0xff, type, ...vlq(b.length), ...b]; };
const midi = path.join(folder, "Song.mid");
fs.writeFileSync(midi, Buffer.concat([
  chunk("MThd", [0, 1, 0, 4, 0, 96]),
  track([[0, 0xff, 0x51, 3, 0x07, 0xa1, 0x20], [0, 0xff, 0x58, 4, 6, 3, 24, 8]]), // 120 BPM, 6/8
  track([[0, ...text(3, "Lead")], [0, ...text(5, "sa")], [0, 0x90, 64, 100], [90, 0x80, 64, 0], [6, ...text(5, "ku")], [0, 0x90, 66, 100], [90, 0x80, 66, 0]]),
  // Bass: mod wheel 64 (sent twice: the repeat is left out), sustain down an eighth in, a bend
  // up (12288 = +4096) a quarter in, and the pedal let go on the clip's end (6/8: 3 quarters).
  track([[0, ...text(3, "Bass")], [0, 0xb1, 1, 64], [0, 0x91, 40, 90], [48, 0xb1, 64, 127], [48, 0xe1, 0, 96], [24, 0xb1, 1, 64],
    [72, 0x81, 40, 0], [96, 0xb1, 64, 0]]),
  track([[0, 0x99, 36, 100], [48, 0x89, 36, 0]]),
]));
await app.send({ type: "project.new", discardChanges: true });
r = await app.send({ type: "project.import", paths: [midi] });
check("a MIDI file imports: the lyric track, the bass and the drums", r.ok && r.trackIds?.length === 3 && !r.warnings?.length, JSON.stringify(r));
s = await state();
const kits = () => s.tracks.map((t) => t.plugins[0]?.type === "labelDrums").join();
check("channel 10 plays the drum kit", s.tracks[2]?.name === "Drums" && kits() === "false,false,true", kits());
check("an empty song takes the file's time signature", JSON.stringify(s.timeSignature) === "[6,8]", JSON.stringify(s.timeSignature));
const lead = s.tracks.find((t) => t.name === "Lead"), bass = s.tracks.find((t) => t.name === "Bass");
check("lyrics make a vocal track; no lyrics an instrument", lead?.kind === "vocal" && bass?.kind === "instrument", `${lead?.kind} ${bass?.kind}`);
// In 6/8 Label counts eighth notes: the second quarter note of the file is at beat 2.
check("notes in the song's beats (eighths in 6/8)", JSON.stringify(lead?.clips[0]?.notes.map((n) => [n.start, n.lyric])) === JSON.stringify([[0, "sa"], [2, "ku"]]),
  JSON.stringify(lead?.clips[0]?.notes.map((n) => [n.start, n.lyric])));
check("the bass's half note lasts 4 eighths", near(bass?.clips[0]?.notes[0]?.length ?? 0, 4), JSON.stringify(bass?.clips[0]?.notes));
const lanes = bass?.clips[0]?.controllers ?? {};
const lanesAre = (want) => Object.keys(lanes).sort().join() === Object.keys(want).sort().join()
  && Object.entries(want).every(([k, v]) => lanes[k].length === v.length && v.every((x, i) => near(lanes[k][i], x)));
check("its mod wheel, sustain and pitch bend come in as the clip's lanes, in eighths",
  lanesAre({ cc1: [0, 64], cc64: [1, 127, 6 - 1 / 64, 0], pitchBend: [2, 4096] }), JSON.stringify(lanes));

// ---- And back out: File → Export MIDI, read in again ----------------------------------------------
const exported = path.join(folder, "Exported.mid");
r = await app.send({ type: "project.exportMidi", path: exported });
check("the song exports as MIDI", r.ok && fs.existsSync(exported), JSON.stringify(r));
await app.send({ type: "project.new", discardChanges: true });
r = await app.send({ type: "project.import", paths: [exported] });
s = await state();
const again = s.tracks.find((t) => t.name === "Lead");
check("and imports again the same: tracks, 6/8, notes and lyrics",
  r.ok && s.tracks.map((t) => `${t.name}/${t.kind}`).join() === "Lead/vocal,Bass/instrument,Drums/instrument" && kits() === "false,false,true" && JSON.stringify(s.timeSignature) === "[6,8]"
  && JSON.stringify(again?.clips[0]?.notes.map((n) => [n.start, n.pitch, n.lyric])) === JSON.stringify([[0, 64, "sa"], [2, 66, "ku"]]),
  JSON.stringify({ tracks: s.tracks.map((t) => [t.name, t.kind, t.clips[0]?.notes.map((n) => [n.start, n.pitch, n.lyric])]), sig: s.timeSignature }));

// ---- And to another DAW: File → Export DAWproject -------------------------------------------------
const forDaw = path.join(folder, "For a DAW ド.dawproject");
r = await app.send({ type: "project.exportDawProject", path: forDaw });
check("the song exports as a DAWproject file", r.ok && r.path === forDaw && fs.existsSync(forDaw), JSON.stringify(r));
check("and says what doesn't go along", JSON.stringify([...(r.leftOut ?? [])].sort()) === '["plugins","voices"]', JSON.stringify(r.leftOut));
const zipped = fs.readFileSync(forDaw).toString("utf8"); // stored, not compressed: the XML can be read
check("its XML has the tracks and the time signature",
  zipped.startsWith("PK") && ["Lead", "Bass", "Drums"].every((n) => zipped.includes(`name="${n}"`)) && /<TimeSignature [^>]*numerator="6" denominator="8"/.test(zipped),
  zipped.slice(0, 1500));

// ---- And in again: File → Import… takes DAWproject files ------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
r = await app.send({ type: "project.import", paths: [forDaw] });
s = await state();
const returned = s.tracks.find((t) => t.name === "Lead");
check("a DAWproject file imports: its tracks, 6/8 and notes",
  r.ok && s.tracks.map((t) => `${t.name}/${t.kind}`).join() === "Lead/instrument,Bass/instrument,Drums/instrument" && kits() === "false,false,true"
  && JSON.stringify(s.timeSignature) === "[6,8]" && JSON.stringify(returned?.clips[0]?.notes.map((n) => [n.start, n.pitch])) === "[[0,64],[2,66]]",
  JSON.stringify({ r, tracks: s.tracks.map((t) => [t.name, t.kind, t.clips[0]?.notes.map((n) => [n.start, n.pitch])]), sig: s.timeSignature }));
check("and says what plays the notes now", r.warnings?.length === 1 && /built-in instrument/.test(r.warnings[0]), JSON.stringify(r.warnings));
await app.send({ type: "edit.undo" });
check("one undo takes all of it out", (await state()).tracks.length === 0, JSON.stringify((await state()).tracks.map((t) => t.name)));
const midiToo = path.join(folder, "Not one.dawproject");
fs.writeFileSync(midiToo, "hello");
r = await app.send({ type: "project.import", paths: [midiToo] });
check("a file that isn't one is refused by name", !r.ok && r.error === "Not one.dawproject isn't a DAWproject file that can be read.", JSON.stringify(r));
r = await app.send({ type: "project.import", paths: [midiToo, exported, forDaw] });
check("several at once: the good ones come in, the bad one is named", r.ok && r.trackIds?.length === 6 && r.warnings?.some((w) => w.startsWith("Not one")), JSON.stringify(r));

await app.send({ type: "project.new", discardChanges: true });
check("an empty song says so for DAWproject too", !(await app.send({ type: "project.exportDawProject", path: forDaw })).ok);
check("a song without notes says so", !(await app.send({ type: "project.exportMidi", path: exported })).ok);

// ---- Not a song file ---------------------------------------------------------------------------
const broken = path.join(folder, "Broken.ustx");
fs.writeFileSync(broken, "name: [unclosed");
r = await app.send({ type: "project.import", paths: [broken] });
check("a broken file is refused with a reason", !r.ok && /couldn't be read/.test(r.error ?? ""), JSON.stringify(r));

// ---- UTAU's pitch bends (Mode2) -----------------------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
const bent = path.join(folder, "Bent.ust");
fs.writeFileSync(bent, ["[#SETTING]", "Tempo=120", `VoiceDir=${testVoice}`,
  "[#0000]", "Length=480", "Lyric=あ", "NoteNum=60", "PBS=-40;0", "PBW=40,100", "PBY=0,5", "PBM=,s",
  "[#0001]", "Length=480", "Lyric=い", "NoteNum=62", "PBS=-50;0", "PBW=100", "PBY=0", "PBM=s",
  "[#TRACKEND]", ""].join("\r\n"));
r = await app.send({ type: "project.import", paths: [bent] });
check("a UST with pitch bends imports, and says how they came in", r.ok && r.warnings?.some((w) => /pitch curve/.test(w)), JSON.stringify(r.warnings));
s = await state();
const bentTrack = s.tracks.find((t) => t.kind === "vocal");
const pitchCurve = bentTrack?.clips[0]?.curves?.pitch ?? [];
check("its bends are the clip's pitch curve", pitchCurve.length >= 4, JSON.stringify(pitchCurve.slice(0, 12)));
// Curve points are [beat, cents, ...] from the clip's start (bar 1): C4 held 50 cents sharp at beat 0.5.
const centsAt = (beat) => { for (let i = 0; i + 3 < pitchCurve.length; i += 2) if (pitchCurve[i] <= beat && beat <= pitchCurve[i + 2]) return pitchCurve[i + 1] + (pitchCurve[i + 3] - pitchCurve[i + 1]) * (beat - pitchCurve[i]) / ((pitchCurve[i + 2] - pitchCurve[i]) || 1); return null; };
check("C4 bends up half a semitone and holds it", near(centsAt(0.5) ?? 0, 50, 1), String(centsAt(0.5)));
check("the track sings them against flat notes (automatic pitch off)", bentTrack?.vocal?.expression === 0, String(bentTrack?.vocal?.expression));
check("and it sings", await waitFor(async () => {
  const v = (await state()).tracks.find((t) => t.kind === "vocal")?.vocal;
  return v && v.phrases > 0 && v.rendered === v.phrases;
}));

await app.send({ type: "project.new", discardChanges: true });
app.close();
