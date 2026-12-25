// A song sent as one ZIP: exported, opened again from it, and what happens to unsaved work.
// Usage: node song-zip-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "song-zip");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 8000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};

fs.rmSync(scratch, { recursive: true, force: true });
const there = path.join(scratch, "there");
fs.mkdirSync(there, { recursive: true });
const wav = path.join(scratch, "Tone.wav"), n = 48000, b = Buffer.alloc(44 + n * 2);
b.write("RIFF", 0); b.writeUInt32LE(36 + n * 2, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22);
b.writeUInt32LE(48000, 24); b.writeUInt32LE(96000, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(n * 2, 40);
for (let i = 0; i < n; i++) b.writeInt16LE(Math.round(9000 * Math.sin((2 * Math.PI * 330 * i) / 48000)), 44 + i * 2);
fs.writeFileSync(wav, b);

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [wav] });
await app.send({ type: "tempo.set", bpm: 97 });
const saved = await app.send({ type: "project.saveAs", path: path.join(scratch, "My Song.label") });
check("the song is saved", saved.ok, saved.error);
await app.send({ type: "tempo.set", bpm: 98 }); // not saved: the ZIP has the song as it is now
const zip = path.join(there, "Sent.zip");
const out = await app.send({ type: "project.exportZip", path: zip });
check("the ZIP is written", out.ok && fs.existsSync(zip) && out.voices === 0 && out.plugins === 0, JSON.stringify(out));
check("the song stays as it was, with its changes", (await state()).tempos[0].bpm === 98 && (await state()).dirty !== false);

const refused = await app.send({ type: "project.open", path: zip });
check("unsaved work is asked about first", !refused.ok && refused.code === "unsaved" && fs.readdirSync(there).length === 1, JSON.stringify(refused));
const opened = await app.send({ type: "project.open", path: zip, discardChanges: true });
const unpacked = path.join(there, "My Song.label");
check("the ZIP opens", opened.ok && opened.warnings?.[0].includes(unpacked), JSON.stringify(opened));
const s = await state();
check("it's the same song", s.name === "My Song" && s.tempos[0].bpm === 98 && s.tracks.length === 1 && s.tracks[0].clips[0]?.missing !== true, `${s.name} ${s.tempos[0].bpm}`);
check("with its audio, in a folder beside the ZIP", fs.existsSync(path.join(unpacked, "audio", "Tone.wav")) && !fs.existsSync(path.join(unpacked, "versions")));

fs.writeFileSync(path.join(scratch, "Other.zip"), "PK nothing");
const other = await app.send({ type: "project.open", path: path.join(scratch, "Other.zip") });
check("another ZIP is refused", !other.ok, other.error);

const at = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.menus button')].find((b) => b.textContent === 'File').getBoundingClientRect())`).then(JSON.parse);
for (const type of ["mousePressed", "mouseReleased"]) await app.call("Input.dispatchMouseEvent", { type, x: at.left + 5, y: at.top + at.height / 2, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount: 1 });
const items = () => app.evaluate(`[...document.querySelectorAll('.menu-list .menu-label')].map((x) => x.textContent).join('|')`);
await waitFor(async () => (await items()).length > 0);
check("the File menu has both", /Open Song from ZIP…/.test(await items()) && /Export Song as ZIP…/.test(await items()), await items());
await sleep(200);
await shot(app, "file-menu");
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await app.send({ type: "project.new", discardChanges: true });
app.close();
