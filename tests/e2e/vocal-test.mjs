import { fileURLToPath } from "node:url";
// Vocal tracks in the UI: add one, choose a voicebank, draw notes, type lyrics (into a note and as
// a line), watch it render, missing lyrics, save and reopen.
// Usage: node vocal-test.mjs   (app running with the DevTools port; the test voicebank in .work/voice,
// written by run-all.mjs with LabelTests --make-test-voice)
import fs from "node:fs";
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const voice = path.join(scratch, "voice", "Label Test Voice");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const text = (sel) => app.evaluate(`document.querySelector(${JSON.stringify(sel)})?.textContent ?? null`);
const mouse = (type, x, y, buttons, clickCount = 1) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const click = async (x, y, clickCount = 1) => {
  await mouse("mousePressed", x, y, 1, clickCount);
  await mouse("mouseReleased", x, y, 0, clickCount);
  await sleep(250);
};
const dblclick = async (x, y) => { await click(x, y, 1); await click(x, y, 2); };
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(250);
};
const type = async (s) => { await app.call("Input.insertText", { text: s }); await sleep(150); };
const waitFor = async (fn, ms = 20000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};
const vocalTrack = (s) => s.tracks.find((t) => t.kind === "vocal");

check("the test voicebank exists", fs.existsSync(path.join(voice, "oto.ini")), voice);

// ---- Add a vocal track from the + Track menu ------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
await sleep(300);
const addButton = await rect(".add-track");
await click(addButton.left + 20, addButton.top + 10);
const item = await app.evaluate(`JSON.stringify([...document.querySelectorAll('[role=menuitem]')].find(b => b.textContent === 'Vocal Track')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
check("+ Track offers a Vocal Track", item !== null);
await click(item.left + 20, item.top + 8);
let s = await state();
let track = vocalTrack(s);
check("a vocal track is added", track && track.name === "Vocal 1", JSON.stringify(track?.name));
// A new vocal track starts with the voicebank used last (if it's still there), else asks for one.
check("it asks for a voice, or starts with the last one used",
      (await text(".track-voice-choose")) === "Choose voice…" || ((await text(".track-voice-name")) ?? "").length > 0);

// Choosing goes through a folder dialog; tests pass the folder directly (same command).
const notVoice = await app.send({ type: "vocal.setVoice", trackId: track.id, path: path.join(scratch, "media") });
check("a folder that isn't a voicebank is refused with a reason", !notVoice.ok && /oto\.ini/.test(notVoice.error), notVoice.error);
const chosen = await app.send({ type: "vocal.setVoice", trackId: track.id, path: voice });
check("choosing the test voicebank works", chosen.ok && chosen.name === "Label Test Voice", JSON.stringify(chosen));
await sleep(300);
check("the header shows the voice's name", (await text(".track-voice-name")) === "Label Test Voice");

// Pressing the name lists the voices used before, so its folder is looked for once.
const known = (await app.send({ type: "vocal.voices" })).voices;
check("the voice is on the list of voices, first", known[0]?.path === voice && known[0].kind === "utau", JSON.stringify(known.slice(0, 2)));
const nameBox = await rect(".track-voice-name");
await click(nameBox.left + 10, nameBox.top + nameBox.height / 2);
await sleep(400);
const offered = JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll('.menu-list .menu-item')].map((b) => [b.textContent, b.getAttribute('aria-checked')]))`));
check("pressing it lists the voices, this one ticked, and a way to another folder",
  offered[0]?.[1] === "true" && offered[0][0].startsWith("Label Test Voice") && offered.some(([l]) => l === "Choose voice folder…") && offered.some(([l]) => l === "Terms of Label Test Voice…"), JSON.stringify(offered));
await shot(app, "voices");
await app.evaluate(`document.activeElement?.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape", bubbles: true }))`);
check("Escape closes it", (await app.evaluate(`document.querySelector('.menu-list')`)) === null);
const copy = path.join(scratch, "Borrowed Voice");
fs.rmSync(copy, { recursive: true, force: true });
fs.cpSync(voice, copy, { recursive: true });
await app.send({ type: "vocal.setVoice", trackId: track.id, path: copy });
await app.send({ type: "vocal.setVoice", trackId: track.id, path: voice });
fs.rmSync(copy, { recursive: true, force: true });
const gone = await app.send({ type: "vocal.setVoice", trackId: track.id, path: copy });
check("a voice whose folder is gone says so, and leaves the list", !gone.ok && gone.error.includes("any more") && !(await app.send({ type: "vocal.voices" })).voices.some((v) => v.path === copy), gone.error);

// ---- A clip, notes, and the piano roll's vocal mode -----------------------------------------
const lane = await rect(".lane");
await dblclick(lane.left + 10, lane.top + 40);
s = await state();
track = vocalTrack(s);
check("double-clicking a vocal lane adds a clip", track.clips.length === 1);
const clipBox = await rect(`[data-clip-id="${track.clips[0].id}"]`);
await dblclick(clipBox.left + 30, clipBox.top + 40);
await sleep(400);
check("double-clicking the clip opens the piano roll", (await rect(".piano-roll")) !== null);
check("the piano roll has a Lyrics button", await app.evaluate(`[...document.querySelectorAll('.piano-roll-bar button')].some(b => b.textContent === 'Lyrics…')`));

const grid = await rect(".pr-grid");
const pxPerBeat = await app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.pr-grid')).getPropertyValue('--beat'))`);
const yOf = (pitch) => grid.top + (127 - pitch) * 20 /* a vocal clip's row */ + 10;
const xOf = (beat) => grid.left + beat * pxPerBeat;
// Around middle C: the piano roll opens centred there.
for (const [beat, pitch] of [[0, 60], [1, 62], [2, 64], [3, 62]]) await click(xOf(beat) + 3, yOf(pitch));
s = await state();
let notes = vocalTrack(s).clips[0].notes;
check("new notes on a vocal track sing 'a' by default", notes.length === 4 && notes.every((n) => n.lyric === "a"), JSON.stringify(notes.map((n) => n.lyric)));

// A lyric line through the Lyrics panel: kana, split one syllable per note.
await key("Escape", "Escape", 27); // clear the note selection: the line fills every note
const lyricsButton = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.piano-roll-bar button')].find(b => b.textContent === 'Lyrics…').getBoundingClientRect())`).then(JSON.parse);
await click(lyricsButton.left + 10, lyricsButton.top + 8);
check("the Lyrics panel opens with the text field focused", await app.evaluate(`document.activeElement?.classList.contains('pr-lyrics-text')`));
await type("さくらさ");
await key("Enter", "Enter", 13);
await sleep(300);
s = await state();
notes = [...vocalTrack(s).clips[0].notes].sort((a, b) => a.start - b.start);
check("a typed line fills the notes in time order, one syllable each", notes.map((n) => n.lyric).join(" ") === "さ く ら さ", notes.map((n) => n.lyric).join(" "));
check("the panel closes after applying", (await rect(".pr-lyrics")) === null);

// Into one note: double-click it, type romaji, Tab to the next note, type, Enter.
await dblclick(xOf(1) + 8, yOf(62));
check("double-clicking a note opens its lyric field", await app.evaluate(`document.activeElement?.classList.contains('pr-lyric-field')`));
await type("mo");
await key("Tab", "Tab", 9);
check("Tab moves to the next note's lyric", await app.evaluate(`document.activeElement?.classList.contains('pr-lyric-field')`));
await type("ra");
await key("Enter", "Enter", 13);
await sleep(300);
s = await state();
notes = [...vocalTrack(s).clips[0].notes].sort((a, b) => a.start - b.start);
check("lyrics typed into notes are kept as typed", notes.map((n) => n.lyric).join(" ") === "さ mo ra さ", notes.map((n) => n.lyric).join(" "));
check("notes show their lyrics", (await app.evaluate(`[...document.querySelectorAll('.pr-lyric')].map(e => e.textContent).sort().join(' ')`)) === "mo ra さ さ");

// One Ctrl+Z undoes the last lyric edit.
await key("z", "KeyZ", 90, 2);
s = await state();
notes = [...vocalTrack(s).clips[0].notes].sort((a, b) => a.start - b.start);
check("Ctrl+Z undoes a lyric edit", notes[2].lyric === "ら", notes.map((n) => n.lyric).join(" "));

// ---- Rendering --------------------------------------------------------------------------------
const rendered = await waitFor(async () => {
  const v = vocalTrack(await state()).vocal;
  return v.phrases === 1 && v.rendered === 1;
});
check("the phrase renders in the background", rendered, JSON.stringify(vocalTrack(await state()).vocal));
check("the header shows no warning when every lyric has a sound", (await text(".track-voice-status")) === null);

// A lyric the bank lacks is reported (and sung on its vowel).
const clipId = vocalTrack(await state()).clips[0].id;
await app.send({ type: "clip.setLyrics", id: clipId, text: "ぱ", indices: [0] });
await waitFor(async () => vocalTrack(await state()).vocal.missing.length === 1);
s = await state();
check("a lyric with no sound in the bank is listed as missing", JSON.stringify(vocalTrack(s).vocal.missing) === JSON.stringify(["ぱ"]), JSON.stringify(vocalTrack(s).vocal));
check("the header says so", /1 lyric missing/.test((await text(".track-voice-status")) ?? ""), await text(".track-voice-status"));
await key("Escape", "Escape", 27);
await key("Escape", "Escape", 27);
await waitFor(async () => !(await app.evaluate(`!!document.querySelector('.piano-roll')`)));

// A click on that opens the clip with the note selected.
const selectedLyrics = () => app.evaluate(`[...document.querySelectorAll('.pr-lyric[data-selected="true"]')].map((n) => n.textContent.trim()).join(' ')`);
await app.evaluate(`document.querySelector('.track-header button.track-voice-status').click()`);
check("a click on it shows the note", await waitFor(async () => (await selectedLyrics()) === "ぱ"), await selectedLyrics());
await shot(app, "vocal-missing-lyric");
await key("Escape", "Escape", 27);
check("Escape lets go of it", await waitFor(async () => (await selectedLyrics()) === ""), await selectedLyrics());
await app.evaluate(`document.querySelector('.pr-voice button.track-voice-status').click()`);
check("the same in the editor's side panel", await waitFor(async () => (await selectedLyrics()) === "ぱ"), await selectedLyrics());
await key("z", "KeyZ", 90, 2);
await key("Escape", "Escape", 27);
await key("Escape", "Escape", 27);

// ---- A recording the voicebank lists but doesn't have -------------------------------------------
const incomplete = path.join(scratch, "Incomplete Voice");
fs.rmSync(incomplete, { recursive: true, force: true });
fs.cpSync(voice, incomplete, { recursive: true });
fs.renameSync(path.join(incomplete, "ら.wav"), path.join(incomplete, "ら.away"));
const ofTrack = async () => vocalTrack(await state()).vocal;
const headerStatus = () => app.evaluate(`document.querySelector('.track-header .track-voice-status')?.textContent ?? null`);
await app.send({ type: "vocal.setVoice", trackId: track.id, path: incomplete });
await app.send({ type: "clip.setLyrics", id: clipId, text: "ら", indices: [0] });
check("a sound whose recording is missing is reported", await waitFor(async () => (await ofTrack()).unplayable.some((u) => u.lyric === "ら" && u.file.endsWith("ら.wav")), 30000), JSON.stringify((await ofTrack()).unplayable));
check("the header says a sound is silent", await waitFor(async () => (await headerStatus()) === "1 sound silent"), await headerStatus());
const silentTip = await app.evaluate(`document.querySelector('.track-header .track-voice-status')?.title ?? ""`);
check("…and its tooltip names the recording", silentTip.includes("ら.wav"), silentTip);
await shot(app, "vocal-silent-sound");
await app.evaluate(`document.querySelector('.track-header button.track-voice-status').click()`);
check("a click on it shows the notes", await waitFor(async () => (await selectedLyrics()).split(" ").every((l) => l === "ら") && (await selectedLyrics()) !== ""), await selectedLyrics());
await key("Escape", "Escape", 27);
await key("Escape", "Escape", 27);
fs.renameSync(path.join(incomplete, "ら.away"), path.join(incomplete, "ら.wav"));
await app.send({ type: "clip.setLyrics", id: clipId, text: "さ", indices: [0] });
check("put back, it's sung after the next edit", await waitFor(async () => (await ofTrack()).unplayable.length === 0 && (await headerStatus()) === null, 30000), JSON.stringify((await ofTrack()).unplayable));
await app.send({ type: "edit.undo" });
await app.send({ type: "edit.undo" });
await app.send({ type: "vocal.setVoice", trackId: track.id, path: voice });
await waitFor(async () => { const v = await ofTrack(); return v.voice.path === voice && v.silent.length === 0 && v.rendered === v.phrases; }, 30000);
fs.rmSync(incomplete, { recursive: true, force: true });

// ---- What isn't sung yet is hatched ---------------------------------------------------------
// Many phrases at once, all different, so some are still being sung when the clip first shows.
const many = await app.send({ type: "clip.addMidi", trackId: vocalTrack(await state()).id, start: 60, length: 60 });
const filled = await app.send({ type: "clip.setNotes", id: many.id, action: "Add Notes", notes: Array.from({ length: 24 }, (_, i) => ({ pitch: 52 + i, start: i * 5, length: 4, velocity: 100, lyric: "ら" })) });
await waitFor(() => app.evaluate(`document.querySelectorAll('.clip .silent-phrase').length > 0`), 5000);
const first = await app.evaluate(`document.querySelectorAll('.clip .silent-phrase').length`);
const silentAtFirst = vocalTrack(await state()).vocal.silent;
check("phrases still being sung are hatched on their clip", filled.ok && first > 0, JSON.stringify({ first, reply: filled.error }));
check("…each with its time, none failed", silentAtFirst.length % 3 === 0 && silentAtFirst.every((v, i) => (i % 3 === 0 ? v >= 60 : i % 3 === 1 ? v > silentAtFirst[i - 1] : v === 0)), JSON.stringify(silentAtFirst.slice(0, 6)));
check("…and the first says it's being prepared", (await app.evaluate(`[...document.querySelectorAll('.clip .silent-phrase')].map((e) => e.textContent).filter(Boolean).join()`)) === "Preparing…");
await shot(app, "unrendered");
check("the hatching goes as they finish", await waitFor(async () => vocalTrack(await state()).vocal.silent.length === 0
  && (await app.evaluate(`document.querySelectorAll('.silent-phrase').length`)) === 0, 60000));
await app.send({ type: "edit.undo" });
await app.send({ type: "edit.undo" });

// ---- Save, reopen ---------------------------------------------------------------------------
const bundle = path.join(scratch, "Vocal Song.label");
fs.rmSync(bundle, { recursive: true, force: true });
check("save as", (await app.send({ type: "project.saveAs", path: bundle })).ok);
await app.send({ type: "project.new" });
const opened = await app.send({ type: "project.open", path: bundle });
check("reopens without warnings", opened.ok && !(opened.warnings?.length), JSON.stringify(opened));
s = await state();
track = vocalTrack(s);
notes = [...(track?.clips[0]?.notes ?? [])].sort((a, b) => a.start - b.start);
check("the vocal track, its voice and its lyrics come back",
      track?.vocal?.voice?.name === "Label Test Voice" && notes.map((n) => n.lyric).join(" ") === "さ mo ら さ", notes.map((n) => n.lyric).join(" "));
const json = JSON.parse(fs.readFileSync(path.join(bundle, "project.json"), "utf8"));
check("project.json is version 10 or later with a vocal track", json.version >= 10 && json.tracks[0].kind === "vocal" && json.tracks[0].voice === voice);

await app.screenshot(path.join(scratch, "vocal-test.png"));
await app.send({ type: "project.new", discardChanges: true });
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
