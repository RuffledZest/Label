import { fileURLToPath } from "node:url";
// Takes and comping (M5 step 2): punch in over a clip (a take folder: the old clip stays as a
// take), comp in the Takes editor (swipe, click a name, drag a join, undo), loop recording (a
// take per pass), split/move a folder, save and reopen, flatten, and the ruler range.
// Needs a microphone. Usage: node takes-test.mjs <exe>
import { execSync, spawn, spawnSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const exe = process.argv[2];
const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const env = { ...process.env, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: "--remote-debugging-port=9222" };
const running = () => execSync('tasklist /FI "IMAGENAME eq Label.exe"').toString().includes("Label.exe");
const kill = () => { try { execSync("taskkill /F /IM Label.exe", { stdio: "ignore" }); } catch {} };

if (running()) {
  console.log("FAIL  Label is already running: close it first (this test would discard its unsaved work)");
  process.exit(0);
}

fs.mkdirSync(scratch, { recursive: true });
if (!fs.existsSync(path.join(scratch, "media", "Chord.wav")))
  spawnSync(process.execPath, [path.join(here, "makewav.mjs"), path.join(scratch, "media")], { stdio: "ignore" });
fs.rmSync(path.join(process.env.LOCALAPPDATA, "Label", "Recovery"), { recursive: true, force: true });

spawn(exe, [], { env, detached: true, stdio: "ignore" }).unref();
await sleep(8000);
const app = await connect();
await sleep(1000);

const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 6000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await fn()) return true;
  return false;
};
const mouse = (type, x, y, buttons, clickCount = 1) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const click = async (x, y, clickCount = 1) => {
  await mouse("mousePressed", x, y, 1, clickCount);
  await mouse("mouseReleased", x, y, 0, clickCount);
  await sleep(300);
};
const drag = async (x1, y1, x2, y2) => {
  await mouse("mousePressed", x1, y1, 1);
  for (let i = 1; i <= 10; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 10, y1 + ((y2 - y1) * i) / 10, 1);
  await mouse("mouseReleased", x2, y2, 0);
  await sleep(500);
};
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const folders = (s) => s.tracks[0].clips.filter((c) => c.kind === "takes");
const takeAt = (folder, t) => folder.comp.find((seg) => t >= seg.start && t < seg.end)?.take;
const near = (a, b, tolerance = 0.06) => Math.abs(a - b) < tolerance;
const record = async (seconds) => {
  await app.send({ type: "transport.record" });
  await waitFor(async () => (await state()).recording);
  await sleep(seconds * 1000);
  await app.send({ type: "transport.record" });
  await waitFor(async () => !(await state()).recording);
};

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Chord.wav")], start: 0 });
let s = await state();
const trackId = s.tracks[0].id;

await app.send({ type: "track.setArm", id: trackId, on: true });
if (!(await waitFor(async () => (await state()).tracks[0].armed, 8000))) {
  console.log("FAIL  no microphone to record from");
  kill();
  process.exit(0);
}

// ---- Punch in over the clip: 2 s to 3.5 s ----------------------------------------------------
let r = await app.send({ type: "transport.setPunch", on: true });
await app.send({ type: "transport.setLoop", on: false });
r = await app.send({ type: "transport.record" });
check("punch without a range says to set one", !r.ok && r.code === "noRange", r.error ?? "");
await app.send({ type: "transport.setRange", start: 2, end: 3.5 });
await app.send({ type: "transport.seek", time: 0.5 });
await record(3.8);
await waitFor(async () => folders(await state()).length === 1);
s = await state();
let folder = folders(s)[0];
check("punching over a clip makes a take folder", !!folder && s.tracks[0].clips.length === 1, s.tracks[0].clips.map((c) => c.kind).join(","));
check("the old clip is the folder's first take", folder?.takes.length === 2 && folder.takes[0].name === "Chord", folder?.takes.map((t) => t.name).join(", "));
const older = folder?.takes[0].id, punched = folder?.takes[1].id;
check(
  "the punch plays inside the range, the old take outside it",
  folder && takeAt(folder, 1) === older && takeAt(folder, 2.7) === punched && takeAt(folder, 4.5) === older
    && folder.comp.some((seg) => seg.take === punched && near(seg.start, 2) && near(seg.end, 3.5)),
  folder?.comp.map((seg) => `${seg.take}@${seg.start.toFixed(2)}-${seg.end.toFixed(2)}`).join(" "),
);
check("the folder spans the old clip", folder && near(folder.start, 0) && near(folder.length, 6, 0.1));
check("the arrangement shows it as one clip with its takes", await app.evaluate(
  `(document.querySelector('.clip[data-kind="takes"] .clip-name')?.textContent ?? "").includes("2 takes")`));

// ---- Takes editor --------------------------------------------------------------------------
const folderRect = await rectOf(`[data-clip-id="${folder.id}"]`);
await click(folderRect.x + folderRect.width / 2, folderRect.y + folderRect.height / 2);
await click(folderRect.x + folderRect.width / 2, folderRect.y + folderRect.height / 2, 2);
check("double-clicking the folder opens the Takes editor", await waitFor(() => app.evaluate(`!!document.querySelector(".takes-editor")`)));
check("it has the comp and a lane per take", (await app.evaluate(`document.querySelectorAll(".takes-editor .takes-row").length`)) === 3);
await sleep(600);
await app.screenshot(path.join(scratch, "takes-editor.png"));

// Lane geometry: names are 140 px wide; the view runs from 0 to the folder's end + 0.5 s.
const geometry = JSON.parse(await app.evaluate(`JSON.stringify((() => {
  const c = document.querySelector(".takes-content").getBoundingClientRect();
  return { left: c.left, width: c.width };
})())`));
const pps = (geometry.width - 140) / (folder.start + folder.length + 0.5);
const xAt = (t) => geometry.left + 140 + t * pps;
const laneY = async (take) => {
  const rect = await rectOf(`.takes-row[data-take="${take}"] .takes-lane`);
  return rect.y + rect.height / 2;
};

await drag(xAt(2.3), await laneY(older), xAt(3.0), await laneY(older));
await waitFor(async () => takeAt(folders(await state())[0], 2.6) === older);
folder = folders(await state())[0];
check("swiping across a take makes it play there", takeAt(folder, 2.6) === older && takeAt(folder, 2.15) === punched && takeAt(folder, 3.2) === punched,
      folder.comp.map((seg) => `${seg.take}@${seg.start.toFixed(2)}-${seg.end.toFixed(2)}`).join(" "));

// Drag the join at 3.0 s in the comp lane to 3.3 s: the older take plays on until there.
const compLane = await rectOf(`.takes-row[data-comp="true"] .takes-lane`);
await drag(xAt(3.0), compLane.y + compLane.height / 2, xAt(3.3), compLane.y + compLane.height / 2);
await waitFor(async () => takeAt(folders(await state())[0], 3.15) === older);
folder = folders(await state())[0];
check("dragging a join in the comp moves it", takeAt(folder, 3.15) === older && takeAt(folder, 3.4) === punched,
      folder.comp.map((seg) => `${seg.take}@${seg.start.toFixed(2)}-${seg.end.toFixed(2)}`).join(" "));

// A click on a take's name uses all of it.
await app.evaluate(`document.querySelector('.takes-row[data-take="${punched}"] .takes-name-button').click()`);
await waitFor(async () => takeAt(folders(await state())[0], 2.6) === punched);
folder = folders(await state())[0];
check("clicking a take's name uses all of it", takeAt(folder, 2.6) === punched && takeAt(folder, 3.15) === punched && takeAt(folder, 1) === older);

await app.send({ type: "edit.undo" });
folder = folders(await state())[0];
check("undo brings the comp before it back", takeAt(folder, 3.15) === older);

await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
check("Esc closes the Takes editor", await waitFor(() => app.evaluate(`!document.querySelector(".takes-editor")`)));

// ---- Loop recording: 8 s to 10.5 s, a take per pass ------------------------------------------
await app.send({ type: "transport.setPunch", on: false });
await app.send({ type: "transport.setRange", start: 8, end: 10.5 });
await app.send({ type: "transport.setLoop", on: true });
await app.send({ type: "transport.record" });
await waitFor(async () => (await state()).recording);
await sleep(3600);
const label = await app.evaluate(`document.querySelector(".live-take-label")?.textContent ?? ""`);
check("while loop recording, the lane shows which take is recording", label === "Recording take 2", label);
await sleep(3000);
await app.send({ type: "transport.record" });
await waitFor(async () => folders(await state()).length === 2, 8000);
s = await state();
const looped = folders(s).find((f) => f.start > 7);
check("loop recording makes a folder with a take per pass", looped?.takes.length === 3, `${looped?.takes.length} takes`);
check("the folder covers the range", looped && near(looped.start, 8) && near(looped.start + looped.length, 10.5), looped && `${looped.start}+${looped.length}`);
check("the newest pass plays first", looped && takeAt(looped, 8.2) === looped.takes[2].id);

// ---- Edit folders like clips ----------------------------------------------------------------
r = await app.send({ type: "clip.split", id: looped.id, time: 9 });
s = await state();
check("splitting a folder makes two folders", r.ok && folders(s).length === 3, r.error ?? "");
const right = folders(s).find((f) => near(f.start, 9));
r = await app.send({ type: "clip.move", id: right.id, start: 13 });
s = await state();
const moved = folders(s).find((f) => f.id === right.id);
check("a folder moves with its takes", moved && near(moved.start, 13) && moved.takes.every((t) => t.start >= 12 - 1e-6), moved && moved.takes.map((t) => t.start.toFixed(2)).join(","));

// Trim, copy and paste, duplicate, delete: like any clip (each undone, so the rest sees 3 folders).
r = await app.send({ type: "clip.trim", id: moved.id, start: 13.2, length: 1 });
s = await state();
const trimmed = folders(s).find((f) => f.id === moved.id);
check("trimming a folder shortens it and keeps every take", r.ok && trimmed && near(trimmed.start, 13.2) && near(trimmed.length, 1) && trimmed.takes.length === moved.takes.length,
  r.error ?? (trimmed && `${trimmed.start}+${trimmed.length}, ${trimmed.takes.length} takes`));
await app.send({ type: "edit.undo" });
check("…undo puts its length back", near(folders(await state()).find((f) => f.id === moved.id)?.length ?? 0, moved.length));

await app.send({ type: "clip.copy", id: moved.id });
r = await app.send({ type: "clip.paste", start: 20 });
s = await state();
const pasted = folders(s).find((f) => near(f.start, 20));
check("a copied folder pastes with its takes and comp", r.ok && pasted && pasted.id !== moved.id && pasted.takes.length === moved.takes.length
  && pasted.comp.length === moved.comp.length, r.error ?? JSON.stringify(folders(s).map((f) => f.start)));
await app.send({ type: "edit.undo" });

r = await app.send({ type: "clip.duplicate", id: moved.id });
s = await state();
const duplicate = folders(s).find((f) => near(f.start, moved.start + moved.length));
check("Ctrl+D duplicates a folder right after it", r.ok && duplicate && duplicate.takes.length === moved.takes.length,
  r.error ?? JSON.stringify(folders(s).map((f) => `${f.start}+${f.length}`)));
await app.send({ type: "edit.undo" });

r = await app.send({ type: "clip.delete", id: moved.id });
check("deleting a folder removes it and its takes", r.ok && folders(await state()).length === 3 - 1 && !folders(await state()).some((f) => f.id === moved.id));
await app.send({ type: "edit.undo" });
s = await state();
check("…and one undo brings it back, takes and all", folders(s).length === 3 && folders(s).find((f) => near(f.start, 13))?.takes.length === moved.takes.length);

// ---- Save, reopen ---------------------------------------------------------------------------
const song = path.join(scratch, "Takes.label");
fs.rmSync(song, { recursive: true, force: true });
r = await app.send({ type: "project.saveAs", path: song });
check("the song saves", r.ok, r.error ?? "");
const json = JSON.parse(fs.readFileSync(path.join(song, "project.json"), "utf8"));
check("project.json has the take folders", json.version === 7 && json.tracks[0].takeFolders?.length === 3);
await app.send({ type: "project.new", discardChanges: true });
r = await app.send({ type: "project.open", path: song });
s = await state();
check("reopened, the folders and their comps are back", r.ok && folders(s).length === 3 && folders(s).some((f) => f.takes.length === 2 && f.comp.length >= 3),
      r.error ?? (r.warnings ?? []).join("; "));

// ---- Flatten --------------------------------------------------------------------------------
const first = folders(s).find((f) => near(f.start, 0));
await app.send({ type: "takes.flatten", id: first.id });
s = await state();
check("flatten leaves ordinary clips playing the comp", folders(s).length === 2 && s.tracks[0].clips.filter((c) => c.kind === "audio" && c.start < 6.5).length >= 3);
await app.send({ type: "edit.undo" });
check("undo brings the folder back", folders(await state()).length === 3);

// ---- The ruler range ------------------------------------------------------------------------
await app.send({ type: "transport.setRange" });
s = await state();
const strip = await rectOf(".range-strip");
const endMarker = await rectOf(".end-marker");
const rulerPps = (endMarker.x - strip.x) / s.end;
await drag(strip.x + 1 * rulerPps, strip.y + 4, strip.x + 2 * rulerPps, strip.y + 4);
s = await state();
check("dragging the ruler's top strip sets a range", s.range && near(s.range.start, 1, 0.13) && near(s.range.end, 2, 0.13), JSON.stringify(s.range));
const loopBefore = s.loop;
await click(strip.x + 1.5 * rulerPps, strip.y + 4);
check("clicking the range turns looping on or off", (await state()).loop === !loopBefore);
await click(strip.x + 1.5 * rulerPps, strip.y + 4, 2);
await sleep(300);
check("double-clicking the range removes it", (await state()).range === null);

await app.send({ type: "track.setArm", id: (await state()).tracks[0].id, on: false });
console.log(app.logs.filter((l) => l.startsWith("EXCEPTION")).join("\n"));
app.close();
kill();
