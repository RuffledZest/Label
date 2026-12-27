// A take on a track of its own (the Takes editor's Copy to a New Track): the song with takes is written as a
// file, so this needs no microphone (takes-test.mjs records its takes).
// Usage: node take-copy-test.mjs   (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const work = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const bundle = path.join(work, "take-copy", "Layers.label");
fs.rmSync(path.dirname(bundle), { recursive: true, force: true });
fs.mkdirSync(path.dirname(bundle), { recursive: true });

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await fn()) return true;
  return false;
};
const press = async (sel, { button = "left", clicks = 1 } = {}) => {
  const r = JSON.parse(await app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`));
  if (!r) throw new Error(`Nothing at ${sel}`);
  for (const [type, held] of [["mousePressed", 1], ["mouseReleased", 0]])
    await app.call("Input.dispatchMouseEvent", { type, x: r.left + Math.min(r.width / 2, 60), y: r.top + r.height / 2, button, buttons: held && (button === "right" ? 2 : 1), clickCount: clicks });
  await sleep(300);
};

// ---- A song with two takes of four seconds --------------------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [path.join(work, "media", "Chord.wav")], start: 0 });
await app.send({ type: "track.rename", id: (await state()).tracks[0].id, name: "Lead" });
check("saved", (await app.send({ type: "project.saveAs", path: bundle })).ok);
await app.send({ type: "project.new", discardChanges: true });
const file = path.join(bundle, "project.json");
const song = JSON.parse(fs.readFileSync(file, "utf8"));
const source = song.tracks[0].clips[0].source;
song.tracks[0].clips = [];
song.tracks[0].takeFolders = [{
  name: "Lead", start: 0, end: 2, nextTake: 3,
  takes: [1, 2].map((id) => ({ id, name: `Take ${id}`, source, start: 0, end: 2, offset: 0, gainDb: 0 })),
  comp: [{ start: 0, end: 1, take: 1 }, { start: 1, end: 2, take: 2 }],
}];
fs.writeFileSync(file, JSON.stringify(song));
const opened = await app.send({ type: "project.open", path: bundle });
let s = await state();
const folder = s.tracks[0].clips.find((c) => c.kind === "takes");
check("the song opens with its takes", opened.ok && folder?.takes.length === 2, opened.error ?? JSON.stringify(s.tracks[0].clips));

// ---- From the take's own button and menu ----------------------------------------------------------------
await waitFor(() => app.evaluate(`!!document.querySelector('[data-clip-id="${folder.id}"]')`));
await press(`[data-clip-id="${folder.id}"]`, { clicks: 2 });
await waitFor(() => app.evaluate(`!!document.querySelector(".takes-row[data-take]")`));
await press(`.takes-row[data-take="1"] .takes-name-button`, { button: "right" });
await shot(app, "take-menu");
await app.evaluate(`[...document.querySelectorAll(".menu-item")].find((b) => b.textContent.trim() === "Copy to a New Track")?.click(); true`);
await waitFor(async () => (await state()).tracks.length === 2);
s = await state();
check("a take goes to a new track below, whole", s.tracks[1]?.name === "Lead 2" && s.tracks[1].clips.length === 1 && s.tracks[1].clips[0].kind === "audio" && Math.abs(s.tracks[1].clips[0].length - 2) < 0.01,
  JSON.stringify(s.tracks.map((t) => [t.name, t.clips.map((c) => [c.kind, c.start, c.length])])));
check("...and stays in its folder, whose editor is still open", s.tracks[0].clips[0].takes.length === 2 && (await app.evaluate(`!!document.querySelector(".takes-row[data-take]")`)));
check("...as one undo step", s.undoName === "Copy Take to New Track", s.undoName);
await app.send({ type: "edit.undo" });
check("...which undo takes back", (await state()).tracks.length === 1);
await press(`.takes-row[data-take="2"] .takes-remove`);
check("the button beside its name does the same", await waitFor(async () => (await state()).tracks.length === 2));
await shot(app, "take-copied");
await app.send({ type: "project.new", discardChanges: true });
process.exit(0);
