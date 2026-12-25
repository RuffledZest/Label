import { fileURLToPath } from "node:url";
// The Lyric sheet (Vocal Pro step 2): a verse can be rewritten from the sheet alone. In the Vocal
// Editor, with the pointer and keyboard as a user would: open the sheet, see one line per phrase
// across the track's clips, rewrite lines (kana, romaji, fewer and more syllables), undo each edit
// in one step, cancel with Escape, jump to a line in another clip, then save and reopen.
// The singer is the synthetic test voicebank (Label never ships voices).
// Usage: node lyrics-sheet-test.mjs   (app running with the DevTools port; test voicebank in .work/voice)
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const voice = path.join(scratch, "voice", "Label Test Voice");
const songPath = path.join(scratch, "lyrics-sheet", "Lyric sheet.label");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1, modifiers = 0) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount, modifiers });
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
const type = async (s) => { await app.call("Input.insertText", { text: s }); await sleep(200); };
const waitFor = async (fn, ms = 10000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};
const CTRL = 2;
const vocalTrack = (s) => s.tracks.find((t) => t.kind === "vocal");
const clipNamed = (s, id) => vocalTrack(s).clips.find((c) => c.id === id);
const lyricsOf = async (id) => clipNamed(await state(), id).notes.map((n) => n.lyric).join(" ");

/** The sheet's lines as shown: [bar, text] each. */
const sheetLines = () =>
  app.evaluate(`JSON.stringify([...document.querySelectorAll('.lyric-line')].map(l => [l.querySelector('.lyric-line-bar').textContent, l.querySelector('input').value]))`).then(JSON.parse);
const sheetTexts = async () => (await sheetLines()).map(([, t]) => t).join(" / ");
const lineBox = (i) => app.evaluate(`JSON.stringify(document.querySelectorAll('.lyric-line input')[${i}]?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const focusedLine = () => app.evaluate(`[...document.querySelectorAll('.lyric-line input')].indexOf(document.activeElement)`);
/** Clicks line i and selects its text, ready to be typed over. */
const editLine = async (i) => {
  const box = await lineBox(i);
  await click(box.left + 20, box.top + box.height / 2);
  await app.evaluate(`document.activeElement.select()`);
};
const escape = () => key("Escape", "Escape", 27);
const enter = () => key("Enter", "Enter", 13);
const undo = async () => {
  // Out of the field first: in a text field Ctrl+Z undoes typing, not the song.
  await app.evaluate(`document.activeElement?.blur()`);
  await key("z", "KeyZ", 90, CTRL);
};

fs.rmSync(path.dirname(songPath), { recursive: true, force: true }); // Save As below makes it anew

// ---- A vocal track: さくら · はな in one clip, かぜ in the next (120 BPM: 0.5 s a beat) -------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const added = await app.send({ type: "track.add", kind: "vocal" });
await app.send({ type: "vocal.setVoice", trackId: added.id, path: voice });
const a = (await app.send({ type: "clip.addMidi", trackId: added.id, start: 1, length: 4 })).id;
const b = (await app.send({ type: "clip.addMidi", trackId: added.id, start: 5, length: 2 })).id;
const note = (start, lyric, pitch = 64) => ({ pitch, start, length: 1, velocity: 100, lyric });
await app.send({ type: "clip.setNotes", id: a, action: "Notes", notes: [note(0, "さ"), note(1, "く"), note(2, "ら"), note(4, "は", 67), note(5, "な", 65)] });
await app.send({ type: "clip.setNotes", id: b, action: "Notes", notes: [note(0, "か"), note(1, "ぜ")] });

const clipBox = await rect(`[data-clip-id="${a}"]`);
await dblclick(clipBox.left + 30, clipBox.top + 30);
check("the first clip opens in the Vocal Editor", await waitFor(async () => (await rect(".pr-lane-tabs")) !== null, 5000));

// ---- Open the sheet: one line per phrase, across both clips ---------------------------------
const toggle = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.piano-roll-bar button')].find(b => b.textContent === 'Lyric sheet')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
check("the editor has a Lyric sheet button", toggle !== null);
await click(toggle.left + 10, toggle.top + 8);
check("the sheet opens beside the grid", (await rect(".lyric-sheet")) !== null);
check("each phrase is a line, in order across the clips", (await sheetTexts()) === "さくら / はな / かぜ", await sheetTexts());
check("each line shows its bar", JSON.stringify((await sheetLines()).map(([bar]) => bar)) === '["1","2","3"]', JSON.stringify(await sheetLines()));
fs.mkdirSync(path.join(scratch, "lyrics-sheet"), { recursive: true });
await app.screenshot(path.join(scratch, "lyrics-sheet", "sheet.png")); // to look at, not checked
check("lines in another clip are marked as such", await app.evaluate(`[...document.querySelectorAll('.lyric-line')].map(l => l.dataset.here).join() === 'true,true,false'`));

// ---- Clicking a line selects its notes and moves the playhead there ---------------------------
await click((await lineBox(1)).left + 20, (await lineBox(1)).top + 8);
check("clicking a line selects its notes in the grid",
  await app.evaluate(`[...document.querySelectorAll('.pr-note')].map(n => n.dataset.selected).join() === 'false,false,false,true,true'`));
check("…and moves the playhead to where it starts", await waitFor(async () => (await app.evaluate(`document.querySelector('.position-clock')?.textContent`)) === "0:03.000", 3000),
  await app.evaluate(`document.querySelector('.position-clock')?.textContent`));
await escape();

// ---- Rewrite a line in kana: one undo step -------------------------------------------------
await editLine(0);
await type("はるか");
await enter();
check("Enter changes the line's notes", await waitFor(async () => (await lyricsOf(a)) === "は る か は な"), await lyricsOf(a));
check("…and moves to the next line", (await focusedLine()) === 1);
check("the sheet shows the new line", await waitFor(async () => (await sheetTexts()) === "はるか / はな / かぜ"), await sheetTexts());
await undo();
check("one undo takes the whole line back", await waitFor(async () => (await lyricsOf(a)) === "さ く ら は な"), await lyricsOf(a));

// ---- Romaji becomes kana ------------------------------------------------------------------
await editLine(0);
await type("sora no");
await enter();
check("a romaji line is sung as kana", await waitFor(async () => (await lyricsOf(a)) === "そ ら の は な"), await lyricsOf(a));
await undo();

// ---- Fewer syllables: the notes left over hold the last one ------------------------------
await editLine(0);
await type("さー");
await enter();
check("fewer syllables: the notes left over hold", await waitFor(async () => (await lyricsOf(a)) === "さ + + は な"), await lyricsOf(a));
check("held notes show as ー", await waitFor(async () => (await sheetLines())[0][1] === "さーー"), JSON.stringify(await sheetLines()));
await undo();

// ---- Words one note later: right-click the note that should hold the one before -------------
await waitFor(async () => (await lyricsOf(a)) === "さ く ら は な");
const noteMenuItem = (label) => `[...document.querySelectorAll('[role^=menuitem]')].find((b) => b.textContent === ${JSON.stringify(label)})`;
const shiftFrom = async (i, label) => {
  const n = await app.evaluate(`JSON.stringify(document.querySelectorAll('.pr-note')[${i}].getBoundingClientRect())`).then(JSON.parse);
  const at = { x: n.left + n.width / 2, y: n.top + n.height / 2, button: "right", clickCount: 1 };
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", ...at, buttons: 2 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", ...at, buttons: 0 });
  await waitFor(() => app.evaluate(`!!${noteMenuItem(label)}`), 3000);
  await sleep(200);
  await app.evaluate(`${noteMenuItem(label)}.click()`);
};
await shiftFrom(1, "Lyrics One Note Later");
check("Lyrics One Note Later: the note holds, the phrase's words move on, the last one gets half a note",
  await waitFor(async () => (await lyricsOf(a)) === "さ + く ら は な"), await lyricsOf(a));
check("the sheet follows", await waitFor(async () => (await sheetTexts()) === "さーくら / はな / かぜ"), await sheetTexts());
await undo();
check("one undo takes it back", await waitFor(async () => (await lyricsOf(a)) === "さ く ら は な"), await lyricsOf(a));
await shiftFrom(0, "Lyrics One Note Earlier");
check("Lyrics One Note Earlier: the word goes and the last note holds", await waitFor(async () => (await lyricsOf(a)) === "く ら + は な"), await lyricsOf(a));
await undo();

// ---- A breath before a phrase ------------------------------------------------------------
await waitFor(async () => (await lyricsOf(a)) === "さ く ら は な");
await shiftFrom(3, "Breathe Before This Note");
check("Breathe Before This Note adds one in the rest before it", await waitFor(async () => (await lyricsOf(a)) === "さ く ら br は な"), await lyricsOf(a));
const breath = clipNamed(await state(), a).notes.find((n) => n.lyric === "br");
check("…0.4 s long, ending where the note starts", Math.abs(breath.start + breath.length - 4) < 0.01 && Math.abs(breath.length - 0.8) < 0.01, JSON.stringify(breath));
check("the sheet shows the words only", (await sheetTexts()) === "さくら / はな / かぜ", await sheetTexts());
await undo();

// ---- More syllables: the line's last note is split for them ------------------------------
await waitFor(async () => (await lyricsOf(a)) === "さ く ら は な");
await editLine(1);
await type("はなび");
await enter();
check("more syllables split the last note, in one undo step",
  await waitFor(async () => (await lyricsOf(a)) === "さ く ら は な び") &&
  JSON.stringify((clipNamed(await state(), a).notes.slice(4)).map((n) => [n.start, n.length, n.pitch])) === "[[5,0.5,65],[5.5,0.5,65]]",
  JSON.stringify(clipNamed(await state(), a).notes.slice(3)));
check("the sheet says what it did", await waitFor(async () => (await app.evaluate(`document.body.textContent`)).includes("split for 1 more syllable"), 3000));
await undo();
check("undo puts the note back whole", await waitFor(async () => JSON.stringify(clipNamed(await state(), a).notes.map((n) => n.lyric + n.length)) === '["さ1","く1","ら1","は1","な1"]'),
  JSON.stringify(clipNamed(await state(), a).notes));

// ---- Escape cancels a line -------------------------------------------------------------
await editLine(0);
await type("ちがう");
await escape();
await sleep(400);
check("Escape leaves the notes as they were", (await lyricsOf(a)) === "さ く ら は な" && (await sheetLines())[0][1] === "さくら", await lyricsOf(a));
await editLine(0);
await type("   ");
await enter();
await sleep(400);
check("an empty line changes nothing", (await lyricsOf(a)) === "さ く ら は な" && (await sheetLines())[0][1] === "さくら");

// ---- A line in the next clip opens that clip in the editor, with the line focused -----------
await click((await lineBox(2)).left + 20, (await lineBox(2)).top + 8);
check("choosing a line in another clip opens it", await waitFor(async () =>
  app.evaluate(`document.querySelectorAll('.pr-note').length === 2 && !!document.querySelector('.lyric-sheet')`), 5000));
check("the sheet stays open, on that line", await waitFor(async () => (await focusedLine()) === 2, 3000), String(await focusedLine()));
await app.evaluate(`document.activeElement.select()`);
await type("そら");
await enter();
check("editing it changes that clip's notes", await waitFor(async () => (await lyricsOf(b)) === "そ ら"), await lyricsOf(b));

// ---- English lines are words --------------------------------------------------------------
await app.send({ type: "vocal.setLanguage", trackId: added.id, language: "en" });
await waitFor(async () => (await app.evaluate(`document.querySelector('.lyric-sheet-hint')?.textContent ?? ""`)).includes("words"), 3000);
await editLine(2);
await type("sky");
await enter();
check("an English line puts a word on each note, holding the rest", await waitFor(async () => (await lyricsOf(b)) === "sky +"), await lyricsOf(b));
await app.send({ type: "vocal.setLanguage", trackId: added.id, language: "ja" });

// ---- The sheet stays closed once closed; edits are saved -----------------------------------
await click((await rect(".lyric-sheet-head .icon-button")).left + 6, (await rect(".lyric-sheet-head .icon-button")).top + 6);
check("the close button hides the sheet", (await rect(".lyric-sheet")) === null);
check("Save As works", (await app.send({ type: "project.saveAs", path: songPath })).ok);
check("the song reopens", (await app.send({ type: "project.open", path: songPath, discardChanges: true })).ok);
const s = await state();
check("the rewritten lines are still there", vocalTrack(s).clips.map((c) => c.notes.map((n) => n.lyric).join(" ")).join(" / ") === "さ く ら は な / sky +",
  vocalTrack(s).clips.map((c) => c.notes.map((n) => n.lyric).join(" ")).join(" / "));

app.close();
