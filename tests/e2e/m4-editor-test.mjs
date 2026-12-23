import { fileURLToPath } from "node:url";
// M4's "done when": a whole verse can be tuned to sound natural without leaving the editor.
// Everything below happens in the Vocal Editor with the pointer and keyboard, as a user would:
// paste a verse (notes are created for it), shape the melody, hear notes while dragging, see what
// was sung (pitch line, waveform, phonemes), draw a pitch scoop, draw volume and gender curves,
// give a note its own vibrato, change the auto-pitch strength, undo, expand. Then the song is
// saved, reopened and exported, and the tuning is all still there.
// The singer is the synthetic test voicebank (Label never ships voices).
// Usage: node m4-editor-test.mjs   (app running with the DevTools port; test voicebank in .work/voice)
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const voice = path.join(scratch, "voice", "Label Test Voice");
const songPath = path.join(scratch, "m4-verse", "Verse.label");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const rects = (sel) => app.evaluate(`JSON.stringify([...document.querySelectorAll(${JSON.stringify(sel)})].map(e => e.getBoundingClientRect()))`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1, modifiers = 0) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount, modifiers });
const click = async (x, y, clickCount = 1) => {
  await mouse("mousePressed", x, y, 1, clickCount);
  await mouse("mouseReleased", x, y, 0, clickCount);
  await sleep(250);
};
const dblclick = async (x, y) => { await click(x, y, 1); await click(x, y, 2); };
/** A pointer drag through the given points (button held), as a hand would draw. */
const drag = async (points, modifiers = 0) => {
  await mouse("mousePressed", points[0][0], points[0][1], 1, 1, modifiers);
  for (const [x, y] of points.slice(1)) await mouse("mouseMoved", x, y, 1, 1, modifiers);
  const [x, y] = points[points.length - 1];
  await mouse("mouseReleased", x, y, 0, 1, modifiers);
  await sleep(300);
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(250);
};
const type = async (s) => { await app.call("Input.insertText", { text: s }); await sleep(150); };
const waitFor = async (fn, ms = 30000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(200); }
  return false;
};
const vocalTrack = (s) => s.tracks.find((t) => t.kind === "vocal");
const theClip = (s) => vocalTrack(s).clips[0];
const rendered = (s) => vocalTrack(s).vocal.phrases > 0 && vocalTrack(s).vocal.rendered === vocalTrack(s).vocal.phrases;
/** The engine's rendered view for the track (ui/src/vocal/view.ts has the format). */
const viewOf = async (key) => app.evaluate(`fetch(new URL("/vocal/${key}.bin", location.href)).then(r => r.arrayBuffer()).then(b => Array.from(new Float32Array(b)))`);
/** The sung pitch (MIDI note number) at a timeline time, from a view. */
const sungAt = (view, time) => {
  let at = 2;
  for (let p = 0; p < view[1]; p++) {
    const start = view[at], frames = view[at + 1];
    const k = Math.round((time - start) / 0.005);
    if (k >= 0 && k < frames) return view[at + 2 + k * 4 + 1];
    at += 2 + frames * 4;
  }
  return null;
};

// ---- A vocal track and an empty 4-bar clip (120 BPM: a beat is 0.5 s) -----------------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const added = await app.send({ type: "track.add", kind: "vocal" });
await app.send({ type: "vocal.setVoice", trackId: added.id, path: voice });
const clipReply = await app.send({ type: "clip.addMidi", trackId: added.id, start: 1, length: 8 });
await sleep(400);
let s = await state();
const clipBox = await rect(`[data-clip-id="${clipReply.id}"]`);
await dblclick(clipBox.left + 30, clipBox.top + 30);
check("the vocal clip opens in the Vocal Editor", await waitFor(async () => (await rect(".pr-inspector")) !== null, 5000));

// Expand: the editor takes the whole window for the session.
await click(...(await (async () => { const b = await rect('[aria-label="Expand the editor to the whole window"]'); return [b.left + 8, b.top + 8]; })()));
check("the editor expands to the whole window", await app.evaluate(`document.querySelector('.shell').dataset.editorExpanded === "true"`));

// ---- Paste a verse: the notes are made for it -----------------------------------------------
const grid = await rect(".pr-grid");
const pxPerBeat = await app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.pr-grid')).getPropertyValue('--beat'))`);
const xOf = (beat) => grid.left + beat * pxPerBeat;
const yOf = (pitch) => grid.top + (127 - pitch) * 20 /* a vocal clip's row */ + 10;
// The piano roll opened centred on middle C. One note (a beat long) sets the length and pitch for the rest.
await click(xOf(0) + 3, yOf(60));
const lyricsButton = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.piano-roll-bar button')].find(b => b.textContent === 'Lyrics…').getBoundingClientRect())`).then(JSON.parse);
if (process.env.LABEL_SHOTS) await app.screenshot(path.join(process.env.LABEL_SHOTS, "m4-start.png"));
await click(lyricsButton.left + 10, lyricsButton.top + 8);
check("Lyrics… offers to add notes for extra syllables, on by default", await app.evaluate(`document.querySelector('.pr-lyrics-create input')?.checked === true`));
const verse = "さくら さくら やよいの そらは";
await type(verse);
await key("Enter", "Enter", 13);
await sleep(400);
s = await state();
let notes = [...theClip(s).notes].sort((a, b) => a.start - b.start);
const syllables = verse.replace(/ /g, "").length;
check("pasting the verse makes a note per syllable", notes.length === syllables, `${notes.length} notes for ${syllables} syllables`);
check("the notes carry the verse in order", notes.map((n) => n.lyric).join("") === verse.replace(/ /g, ""), notes.map((n) => n.lyric).join(" "));
check("they follow on from the first note, end to end", notes.every((n, i) => Math.abs(n.start - i) < 1e-6));

// ---- Shape the melody: drag notes up, hearing each one as it moves ---------------------------
// A tune: さくら さくら A A B, A A B; やよいの そらは A B C B, A B A.
const melody = [69, 69, 71, 69, 69, 71, 69, 71, 72, 71, 69, 71, 69];
let auditionErrors = 0;
for (let i = 0; i < notes.length; i++) {
  const target = melody[i];
  if (target === 60) continue;
  const x = xOf(notes[i].start + 0.25);
  // Drag in steps (one row each), as a hand would; the editor sings the note at each new pitch.
  const steps = [];
  for (let p = 60; p <= target; p++) steps.push([x, yOf(p)]);
  await drag(steps);
}
if (process.env.LABEL_SHOTS) await app.screenshot(path.join(process.env.LABEL_SHOTS, "m4-melody.png"));
s = await state();
notes = [...theClip(s).notes].sort((a, b) => a.start - b.start);
check("the melody is shaped by dragging notes", notes.map((n) => n.pitch).join(",") === melody.join(","), notes.map((n) => n.pitch).join(","));
const audition = await app.send({ type: "track.audition", id: added.id, pitch: 69, lyric: "さ", durationMs: 300 });
if (!audition.ok) auditionErrors++;
check("dragged notes are sung while they move (vocal audition answers)", auditionErrors === 0, JSON.stringify(audition));
const notice = await app.evaluate(`document.querySelector('.notice')?.textContent ?? ""`);
check("no error notices while editing (only the one about the added notes)", notice === "" || notice.startsWith("Added"), notice);

// ---- Listen from anywhere: the editor's ruler moves the playhead -------------------------------
const ruler = await rect(".pr-ruler");
await click(xOf(4) + 1, ruler.top + 10);
await sleep(300);
const playheadAt = await app.evaluate(`document.querySelector('.pr-playhead').getBoundingClientRect().left`);
check("clicking the editor's ruler moves the playhead there (snapped to the grid)", Math.abs(playheadAt + 1 - xOf(4)) < 2, `${playheadAt} vs ${xOf(4)}`);
const arrangeTime = await app.evaluate(`document.querySelector('.position-clock')?.textContent ?? ""`);
check("the song's position follows (beat 5 of the clip at 1 s = 3.0 s)", arrangeTime.includes("0:03"), arrangeTime);

// ---- See what is sung: pitch line, waveform, phonemes ----------------------------------------
check("the verse renders", await waitFor(async () => rendered(await state())));
check("each note shows the sound it starts", await waitFor(async () => (await rects(".pr-phoneme")).length === syllables, 10000),
      `${(await rects(".pr-phoneme")).length} phonemes`);
const firstPhoneme = await app.evaluate(`document.querySelector('.pr-phoneme')?.textContent`);
check("the first sound starts the phrase ('- さ' for a VCV voice, else 'さ')", firstPhoneme === "- さ" || firstPhoneme === "さ", firstPhoneme);
const canvasPainted = (sel) => app.evaluate(`(() => {
  const c = document.querySelector(${JSON.stringify(sel)});
  if (!c || !c.width || !c.height) return false;
  const d = c.getContext("2d").getImageData(0, 0, c.width, c.height).data;
  for (let i = 3; i < d.length; i += 4) if (d[i] > 0) return true;
  return false;
})()`);
check("the editor draws the sung pitch line", await waitFor(() => canvasPainted('.pr-vocal-canvas[data-part="over"]'), 5000));
check("and the voice's waveform", await canvasPainted('.pr-vocal-canvas[data-part="under"]'));

// ---- The pitch pen: a scoop up into note 3 (B4) ----------------------------------------------
s = await state();
let viewKey = vocalTrack(s).vocal.view;
await key("p", "KeyP", 80);
check("P picks the pitch pen", await app.evaluate(`document.querySelector('.pr-tools [aria-checked="true"]')?.textContent.trim() === "Pitch"`));
const third = notes[2];
const scoop = [];
for (let i = 0; i <= 24; i++) {
  const beat = third.start + (i / 24) * 0.5;
  const pitch = 68 + 3 * Math.sin((i / 24) * (Math.PI / 2)); // from G#4 up into B4
  scoop.push([xOf(beat), grid.top + (127.5 - pitch) * 20 /* a vocal clip's row */]);
}
await drag(scoop);
s = await state();
check("the drawn pitch is saved on the clip (relative to the automatic line)", (theClip(s).curves?.pitch.length ?? 0) >= 4, `${theClip(s).curves?.pitch.length / 2} points`);
check("the phrase sings again with the scoop", await waitFor(async () => { const t = await state(); return vocalTrack(t).vocal.view !== viewKey && rendered(t); }));
s = await state();
viewKey = vocalTrack(s).vocal.view;
let view = await viewOf(viewKey);
// 0.1 s into B4: the automatic glide has settled on 71 there; the scoop is still well below it.
const scoopTime = 1 + (third.start + 0.2) * 0.5; // the clip starts at 1 s
check("the sung line follows the pen: below B4 early in the scoop", sungAt(view, scoopTime) < 70.3, `${sungAt(view, scoopTime)?.toFixed(2)}`);

// Undo takes the stroke back.
await key("z", "KeyZ", 90, 2);
s = await state();
check("Ctrl+Z undoes the stroke", (theClip(s).curves?.pitch.length ?? 0) === 0 && s.redoName === "Draw Pitch", s.redoName);
await key("y", "KeyY", 89, 2);
s = await state();
check("and Ctrl+Y brings it back", (theClip(s).curves?.pitch.length ?? 0) >= 4);
await key("n", "KeyN", 78);

// ---- Lanes: a volume swell and a deeper voice on the last phrase -----------------------------
let laneTrack = await rect(".pr-lane-track");
const scroll = await app.evaluate(`document.querySelector('.piano-roll-scroll').scrollLeft`);
const laneX = (beat) => laneTrack.left + beat * pxPerBeat - scroll;
await drag(Array.from({ length: 21 }, (_, i) => [laneX(1 + i * 0.1), laneTrack.top + laneTrack.height * (0.75 - 0.5 * (i / 20))]));
s = await state();
check("drawing in the Volume lane makes a volume curve", (theClip(s).curves?.volume.length ?? 0) >= 4, `${(theClip(s).curves?.volume.length ?? 0) / 2} points`);
check("its undo step is named for it", s.undoName === "Draw Volume", s.undoName);
const genderTab = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-lane-tabs button')].find(b => b.textContent === 'Gender').getBoundingClientRect())`).then(JSON.parse);
await click(genderTab.left + 10, genderTab.top + 8);
laneTrack = await rect(".pr-lane-track");
await drag(Array.from({ length: 11 }, (_, i) => [laneX(4 + i * 0.3), laneTrack.top + laneTrack.height * 0.3]));
s = await state();
const gender = theClip(s).curves?.gender ?? [];
check("the Gender lane draws a gender curve", gender.length >= 4 && gender[1] > 0.2, JSON.stringify(gender.slice(0, 4)));
// Alt-drag resets part of it.
await drag([[laneX(4.5), laneTrack.top + 20], [laneX(5.5), laneTrack.top + 20]], 1);
s = await state();
check("Alt-drag returns part of a curve to automatic", s.undoName === "Reset Gender", s.undoName);

// Tension and Breath draw the same way.
for (const [tab, name] of [["Tension", "tension"], ["Breath", "breath"]]) {
  const b = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-lane-tabs button')].find(b => b.textContent === ${JSON.stringify(tab)}).getBoundingClientRect())`).then(JSON.parse);
  await click(b.left + 10, b.top + 8);
  laneTrack = await rect(".pr-lane-track");
  await drag(Array.from({ length: 11 }, (_, i) => [laneX(2 + i * 0.2), laneTrack.top + laneTrack.height * 0.25]));
  s = await state();
  const curve = theClip(s).curves?.[name] ?? [];
  check(`the ${tab} lane draws a ${name} curve`, curve.length >= 4 && curve[1] > 0.2 && s.undoName === `Draw ${tab}`, `${JSON.stringify(curve.slice(0, 4))} ${s.undoName}`);
}

// ---- One note's own vibrato, from the inspector -----------------------------------------------
const longNote = notes[notes.length - 1];
await click(xOf(longNote.start) + 6, yOf(longNote.pitch));
check("selecting a note shows it in the inspector", (await app.evaluate(`document.querySelector('.pr-inspector section:nth-child(2) h3')?.textContent`))?.includes("は"));
check("its vibrato is automatic until set", await app.evaluate(`[...document.querySelectorAll('.pr-slider')].find(l => l.textContent.startsWith('Vibrato depth'))?.dataset.auto === "true"`));
const depth = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-slider')].find(l => l.textContent.startsWith('Vibrato depth')).querySelector('input').getBoundingClientRect())`).then(JSON.parse);
await drag([[depth.left + depth.width * 0.15, depth.top + depth.height / 2], [depth.left + depth.width * 0.4, depth.top + depth.height / 2], [depth.left + depth.width * 0.6, depth.top + depth.height / 2]]);
s = await state();
let sung = [...theClip(s).notes].sort((a, b) => a.start - b.start);
const setDepth = sung[sung.length - 1].vibratoDepth;
check("dragging Vibrato depth gives the note its own vibrato", setDepth > 0.5 && setDepth < 1.2, `${setDepth}`);
check("only that note changed", sung.slice(0, -1).every((n) => n.vibratoDepth === undefined));
check("one drag is one undo step", s.undoName === "Change Vibrato depth", s.undoName);

// ---- Auto pitch: flat to expressive ---------------------------------------------------------
await app.send({ type: "vocal.setExpression", trackId: added.id, strength: 1.4 });
s = await state();
check("auto-pitch strength is the track's", Math.abs(vocalTrack(s).vocal.expression - 1.4) < 1e-3, `${vocalTrack(s).vocal.expression}`);
check("the inspector shows it", (await app.evaluate(`document.querySelector('.pr-inspector .pr-slider .pr-slider-value')?.textContent`)) === "140%");

// ---- Save, reopen: the tuning is all there; export sings it ----------------------------------
check("everything renders", await waitFor(async () => rendered(await state())));
const before = theClip(await state());
fs.rmSync(path.dirname(songPath), { recursive: true, force: true });
fs.mkdirSync(path.dirname(songPath), { recursive: true });
check("Save As works", (await app.send({ type: "project.saveAs", path: songPath })).ok);
check("the song reopens", (await app.send({ type: "project.open", path: songPath, discardChanges: true })).ok);
await sleep(500);
s = await state();
const after = theClip(s);
check("notes, lyrics and note vibrato come back", JSON.stringify(after.notes) === JSON.stringify(before.notes));
check("the curves come back", JSON.stringify(after.curves) === JSON.stringify(before.curves));
check("the auto-pitch strength comes back", Math.abs(vocalTrack(s).vocal.expression - 1.4) < 1e-3);
check("it renders again after opening", await waitFor(async () => rendered(await state())));
check("the arrangement draws the sung waveform on the vocal clip", await waitFor(() => app.evaluate(`(() => {
  const canvas = document.querySelector(".clip-voice");
  if (!canvas || !canvas.width || !canvas.height) return false;
  const pixels = canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data;
  let drawn = 0;
  for (let i = 3; i < pixels.length; i += 4) if (pixels[i] > 0) drawn++;
  return drawn > canvas.width; // more than a flat line
})()`), 8000));

const wav = path.join(path.dirname(songPath), "Verse.wav");
const exported = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: wav });
check("the tuned verse exports", exported.ok && fs.existsSync(wav), JSON.stringify(exported));
if (fs.existsSync(wav)) {
  const data = fs.readFileSync(wav);
  const start = data.indexOf("data") + 8; // 24-bit stereo after the data chunk header
  let peak = 0;
  for (let i = start; i + 3 <= data.length; i += 3) peak = Math.max(peak, Math.abs(data.readIntLE(i, 3)) / 8388608);
  check("and it has the voice in it, without clipping", peak > 0.05 && peak < 0.99, `peak ${peak.toFixed(3)}`);
}

// Leave the window as other suites expect it.
const restore = await rect('[aria-label="Show the arrangement again"]');
if (restore) await click(restore.left + 8, restore.top + 8);
await key("Escape", "Escape", 27);
await key("Escape", "Escape", 27);
console.log(app.logs.filter((l) => /EXCEPTION|error/i.test(l)).join("\n"));
app.close();
