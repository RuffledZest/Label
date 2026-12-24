import { fileURLToPath } from "node:url";
// English lyrics in the Vocal Editor: switch the track to English in the inspector, paste a line
// onto one note (notes are made per word and syllable), and see which Japanese sounds sing it.
// Usage: node english-test.mjs   (app running with the DevTools port; test voicebank in .work/voice)
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const voice = path.join(here, ".work", "voice", "Label Test Voice");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const click = async (x, y, clickCount = 1) => { await mouse("mousePressed", x, y, 1, clickCount); await mouse("mouseReleased", x, y, 0, clickCount); await sleep(250); };
const key = async (k, code, vk) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk });
  await sleep(250);
};
const waitFor = async (fn, ms = 30000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(200); }
  return false;
};
const vocalTrack = (s) => s.tracks.find((t) => t.kind === "vocal");

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const added = await app.send({ type: "track.add", kind: "vocal" });
await app.send({ type: "vocal.setVoice", trackId: added.id, path: voice });
const clip = await app.send({ type: "clip.addMidi", trackId: added.id, start: 1, length: 4 });
await sleep(300);
const box = await rect(`[data-clip-id="${clip.id}"]`);
await click(box.left + 30, box.top + 30);
await click(box.left + 30, box.top + 30, 2);
check("the Vocal Editor opens", await waitFor(async () => (await rect(".pr-inspector")) !== null, 5000));

// English, from the inspector.
const english = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-language [role=radio]')].find(b => b.textContent === 'English').getBoundingClientRect())`).then(JSON.parse);
await click(english.left + 10, english.top + 8);
let s = await state();
check("the inspector switches the track's lyrics to English", vocalTrack(s).vocal.language === "en");
check("as one undo step", s.undoName === "Sing in English", s.undoName);

// One note, then a line pasted onto it: a note per word, a "+" note per further syllable.
const grid = await rect(".pr-grid");
await click(grid.left + 3, grid.top + (127 - 60) * 20 /* a vocal clip's row */ + 10);
const lyricsButton = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.piano-roll-bar button')].find(b => b.textContent === 'Lyrics…').getBoundingClientRect())`).then(JSON.parse);
await click(lyricsButton.left + 10, lyricsButton.top + 8);
check("the Lyrics box asks for English words", (await app.evaluate(`document.querySelector('.pr-lyrics-text').placeholder`)).includes("English"));
await app.call("Input.insertText", { text: "Sing a song, now!" });
await key("Enter", "Enter", 13);
await sleep(400);
s = await state();
const notes = [...vocalTrack(s).clips[0].notes].sort((a, b) => a.start - b.start);
check("each word gets a note, punctuation dropped", notes.map((n) => n.lyric).join(" ") === "Sing a song now", notes.map((n) => n.lyric).join(" "));

// What is sung: the test voice's Japanese sounds, several per English word.
check("it renders with every sound found", await waitFor(async () => {
  const v = vocalTrack(await state()).vocal;
  return v.phrases > 0 && v.rendered === v.phrases;
}));
s = await state();
check("no missing lyrics", vocalTrack(s).vocal.missing.length === 0, vocalTrack(s).vocal.missing.join(" "));
const sung = (vocalTrack(s).vocal.phonemes[clip.id] ?? []).map((p) => p?.alias ?? "-");
check("'sing' is sung し ん, 'song' そ ん, 'now' な う", sung[0] === "し ん" && sung[2] === "そ ん" && sung[3] === "な う", sung.join(" | "));
check("the editor shows them above the notes", await waitFor(async () => (await app.evaluate(`[...document.querySelectorAll('.pr-phoneme')].map(p => p.textContent).join('|')`)).includes("し ん"), 5000));

await key("Escape", "Escape", 27);
await key("Escape", "Escape", 27);
app.close();
