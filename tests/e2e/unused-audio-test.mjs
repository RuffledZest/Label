// File → Remove Unused Audio…: finds what nothing plays, leaves what the song or an earlier version uses.
// Usage: node unused-audio-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "unused-audio");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 8000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};
const press = async (selector) => {
  const at = JSON.parse(await app.evaluate(`JSON.stringify((${selector})?.getBoundingClientRect() ?? null)`));
  for (const type of ["mousePressed", "mouseReleased"]) await app.call("Input.dispatchMouseEvent", { type, x: at.left + 6, y: at.top + at.height / 2, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount: 1 });
};

fs.rmSync(scratch, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });
const tone = (name, hz) => {
  const n = 24000, b = Buffer.alloc(44 + n * 2), file = path.join(scratch, `${name}.wav`);
  b.write("RIFF", 0); b.writeUInt32LE(36 + n * 2, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22);
  b.writeUInt32LE(48000, 24); b.writeUInt32LE(96000, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(n * 2, 40);
  for (let i = 0; i < n; i++) b.writeInt16LE(Math.round(9000 * Math.sin((2 * Math.PI * hz * i) / 48000)), 44 + i * 2);
  fs.writeFileSync(file, b);
  return file;
};
const files = ["Used", "Before", "Gone"].map((name, i) => tone(name, 220 * (i + 1)));

await app.send({ type: "project.new", discardChanges: true });
const early = await app.send({ type: "project.unusedAudio" });
check("a song never saved is told to save first", !early.ok, early.error);
await app.send({ type: "project.import", paths: files.slice(0, 2) });
const song = path.join(scratch, "Unused.label"), audio = path.join(song, "audio");
await app.send({ type: "project.saveAs", path: song });
const clipOf = async (name) => (await state()).tracks.flatMap((t) => t.clips).find((c) => c.name === name)?.id;
await app.send({ type: "clip.delete", ids: [await clipOf("Before")] });
await app.send({ type: "project.save" }); // the version before this one plays Before.wav
await app.send({ type: "project.import", paths: [files[2]] });
await app.send({ type: "clip.delete", ids: [await clipOf("Gone")] });
check("three files are in the song's folder", fs.readdirSync(audio).length === 3, fs.readdirSync(audio).join());

const found = await app.send({ type: "project.unusedAudio" });
check("the one nothing plays is found, and the one only an earlier version plays",
  found.ok && found.files.map((f) => f.name).join() === "Gone.wav" && found.versionFiles.map((f) => f.name).join() === "Before.wav" && found.versions === 1, JSON.stringify(found));

await press(`[...document.querySelectorAll('.menus button')].find((b) => b.textContent === 'File')`);
await waitFor(() => app.evaluate(`!!document.querySelector('.menu-list')`));
await press(`[...document.querySelectorAll('.menu-list .menu-item')].find((b) => b.textContent.includes('Remove Unused Audio'))`);
const dialog = () => app.evaluate(`document.querySelector('.unused-audio')?.innerText ?? ''`);
check("the dialog lists it with its size", await waitFor(async () => /Gone\.wav\s+47 KB/.test(await dialog())), JSON.stringify(await dialog()));
await sleep(250);
await shot(app, "unused-audio");
await press(`[...document.querySelectorAll('.unused-audio button')].find((b) => b.textContent === 'Move to Bin')`);
check("it goes, the others stay", await waitFor(async () => (await dialog()) === "") && (await waitFor(() => !fs.existsSync(path.join(audio, "Gone.wav")), 4000)) && fs.readdirSync(audio).sort().join() === "Before.wav,Used.wav", fs.readdirSync(audio).join());
const after = await state();
check("nothing can bring the clip back without its sound", !after.canUndo && !after.canPaste);
check("the song still plays its audio", after.tracks.flatMap((t) => t.clips).length === 1 && after.tracks.flatMap((t) => t.clips)[0].missing !== true);

const rest = await app.send({ type: "project.removeUnusedAudio", versions: true });
check("with earlier versions, their audio and they go too", rest.ok && rest.kept === 0 && fs.readdirSync(audio).join() === "Used.wav" && fs.readdirSync(path.join(song, "versions")).length === 0, `${JSON.stringify(rest)} ${fs.readdirSync(audio)}`);
await app.send({ type: "project.save" });
const again = await app.send({ type: "project.open", path: song });
check("the song opens again whole", again.ok && !(again.warnings ?? []).length, JSON.stringify(again));
await app.send({ type: "project.new", discardChanges: true });
app.close();
