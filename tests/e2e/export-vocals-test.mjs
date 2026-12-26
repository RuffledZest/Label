// An export of a song whose vocals are still being sung: it waits for them and says how far they are,
// Cancel ends the wait, no second export starts meanwhile, and the file then has the whole vocal.
// Usage: node export-vocals-test.mjs (app running with the DevTools port; the test voicebank as in vocal-test)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const work = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const out = path.join(work, "export-vocals");
fs.rmSync(out, { recursive: true, force: true });
fs.mkdirSync(out, { recursive: true });
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 20000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};

/** A new song whose vocal has `phrases` phrases, no two alike (a phrase sung before is ready at once). */
let songs = 0;
async function song(phrases) {
  const turn = songs++;
  await app.send({ type: "project.new", discardChanges: true });
  const track = (await app.send({ type: "track.add", kind: "vocal" })).id;
  const voice = await app.send({ type: "vocal.setVoice", trackId: track, path: path.join(work, "voice") });
  if (!voice.ok) check("the test voice sings", false, voice.error);
  const clip = (await app.send({ type: "clip.addMidi", trackId: track, start: 0, length: phrases * 4 })).id;
  const notes = [];
  for (let p = 0; p < phrases; p++)
    for (let n = 0; n < 6; n++)
      notes.push({ pitch: 55 + ((p * 7 + n * 5 + turn * 3) % 17), start: p * 8 + n, length: 1 - ((p + turn * 100) % 90) / 1000 * (n === 5 ? 1 : 0), velocity: 100, lyric: "らりるれろ"[(p + n) % 5] });
  const wrote = await app.send({ type: "clip.setNotes", id: clip, notes });
  if (!wrote.ok) check("the vocal has its notes", false, wrote.error);
}
const sung = async () => (await state()).tracks[0].vocal;
const options = { type: "project.export", format: "wav", bitDepth: 16, sampleRate: 48000 };
await app.evaluate(`window.__progress = []; window.__JUCE__.backend.addEventListener("export.progress", (p) => window.__progress.push(p)); true`);

// Cancel while the vocals are still being sung.
await song(300);
const never = path.join(out, "never.wav");
let ended = null;
void app.send({ ...options, path: never }).then((r) => (ended = r));
await waitFor(async () => (await app.evaluate(`window.__progress.some((p) => p.phrases > 0)`)) || ended !== null);
const first = JSON.parse(await app.evaluate(`JSON.stringify(window.__progress.find((p) => p.phrases > 0) ?? null)`));
check("the export waits for the vocals, and says how many phrases are sung", ended === null && first?.phrases === 300 && first.sung < 300, JSON.stringify([first, ended]));
const second = await app.send({ ...options, path: path.join(out, "second.wav") });
check("a second export doesn't start meanwhile", !second.ok && /already running/.test(second.error), JSON.stringify(second));
const opened = await app.send({ type: "project.new", discardChanges: true });
check("another song waits for it", !opened.ok && /still being exported/.test(opened.error), JSON.stringify(opened));
await app.send({ type: "project.cancelExport" });
check("Cancel ends it at once", await waitFor(() => ended !== null, 1500), JSON.stringify(ended));
check("...and says so", ended !== null && !ended.ok && /cancelled/.test(ended.error), JSON.stringify(ended));
const left = await sung();
check("(the vocals weren't done yet)", left.rendered < left.phrases, `${left.rendered}/${left.phrases}`);
await sleep(1000);
check("nothing was written", !fs.existsSync(never));

// The dialog says what it waits for.
await song(300);
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "e", code: "KeyE", windowsVirtualKeyCode: 69, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "e", code: "KeyE", windowsVirtualKeyCode: 69, modifiers: 2 });
const dialog = `document.querySelector("dialog[open]")`;
const button = (text) => `[...(${dialog}?.querySelectorAll("button") ?? [])].find((b) => b.textContent.trim() === ${JSON.stringify(text)})`;
if (await waitFor(() => app.evaluate(`!!${button("Measure Loudness")}`), 4000)) {
  await app.evaluate(`${button("Measure Loudness")}.click(); true`);
  check("the window says the vocals are sung first", await waitFor(() => app.evaluate(`/Singing the vocals first: \\d+ of 300 phrases/.test(${dialog}?.textContent ?? "")`), 5000), await app.evaluate(`${dialog}?.textContent ?? "no dialog"`));
  await shot(app, "singing");
  await app.evaluate(`${button("Cancel")}?.click(); true`);
  check("its Cancel works", await waitFor(async () => !(await app.evaluate(`/Singing the vocals/.test(document.body.textContent)`)), 2000));
} else check("Ctrl+E offers to measure", false, await app.evaluate(`${dialog}?.textContent ?? "no dialog"`));
for (const key of ["Escape", "Escape"]) {
  for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key, code: key, windowsVirtualKeyCode: 27 });
  await sleep(300);
}

// Left alone, it writes the whole vocal.
await song(20);
const whole = path.join(out, "whole.wav");
const done = await app.send({ ...options, path: whole });
check("the export finishes by itself", done.ok && fs.existsSync(whole), JSON.stringify(done.error ?? ""));
if (done.ok) {
  const wav = fs.readFileSync(whole);
  const at = wav.indexOf("data") + 8;
  const silent = [];
  for (let p = 0; p < 20; p++) {
    let peak = 0;
    const from = at + Math.round((p * 4 + 1) * 48000) * 4; // a second into each phrase (120 BPM, 8 beats each)
    for (let i = from; i < Math.min(from + 48000 * 4, wav.length - 1); i += 4) peak = Math.max(peak, Math.abs(wav.readInt16LE(i)));
    if (peak < 300) silent.push(p + 1);
  }
  check("every phrase is in it", silent.length === 0, `silent: ${silent}`);
}

await app.send({ type: "project.new", discardChanges: true });
app.close();
