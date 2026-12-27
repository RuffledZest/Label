import { fileURLToPath } from "node:url";
// Folder tracks (arranging step 4b): + Track > Folder, putting tracks in (the colour bar's menu,
// Alt+Up/Down, dragging onto the folder's header), the folder's lane overview, collapsing, its
// fader and mute, its automation lanes, its mixer strip, VCA folders (mixing step 4), unpacking and deleting with
// undo, refusals, and save and reopen.
// Usage: node folders-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
fs.mkdirSync(scratch, { recursive: true });
const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const state = async () => (await app.send({ type: "project.state" })).state;
const mouse = (type, x, y, buttons, modifiers = 0) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount: 1, modifiers });
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(400);
};
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 100) {
    if (await fn()) return true;
    await sleep(100);
  }
  return false;
};
/** "Drums Folder 1[Bass Keys] Vox": folders with their tracks in brackets. */
const layout = (s) => {
  let out = "";
  let open = null;
  for (const t of s.tracks) {
    if (open && t.parent !== open) {
      out += "]";
      open = null;
    }
    if (t.kind === "folder") {
      out += `${out ? " " : ""}${t.name}[`;
      open = t.id;
    } else out += `${out && !out.endsWith("[") ? " " : ""}${t.name}`;
  }
  return open ? out + "]" : out;
};
const now = async () => layout(await state());
const idOf = async (name) => (await state()).tracks.find((t) => t.name === name)?.id;
const byName = async (name) => (await state()).tracks.find((t) => t.name === name);
const headerNames = () => app.evaluate(`[...document.querySelectorAll(".arrange-headers .track-rows[data-track] .track-name")].map((b) => b.textContent).join(" ")`);
const rowRect = (id) => app.evaluate(`JSON.stringify(document.querySelector('.arrange-headers .track-rows[data-track="${id}"]')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const nameRect = (id) => app.evaluate(`JSON.stringify(document.querySelector('.arrange-headers .track-rows[data-track="${id}"] .track-name')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const notices = () => app.evaluate(`document.querySelector('.notice')?.textContent ?? ""`);
const clickMenuItem = (text) =>
  app.evaluate(`(() => { const b = [...document.querySelectorAll(".menu-list .menu-item")].find((i) => i.textContent.trim().startsWith(${JSON.stringify(text)})); b?.click(); return !!b; })()`);
const pressColourBar = async (id) => {
  const r = await app.evaluate(`JSON.stringify(document.querySelector('.track-rows[data-track="${id}"] .track-colour')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  await mouse("mousePressed", r.left + r.width / 2, r.top + r.height / 2, 1);
  await mouse("mouseReleased", r.left + r.width / 2, r.top + r.height / 2, 0);
  await sleep(300);
};
const focusName = (id) => app.evaluate(`document.querySelector('.track-rows[data-track="${id}"] .track-name')?.focus(); true`);

// ---- A song: Drums, Bass (a clip), Keys (a clip), Vox, and a reverb bus ----------------------------
await app.send({ type: "project.new", discardChanges: true });
for (const name of ["Drums", "Bass", "Keys", "Vox"]) {
  const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
  await app.send({ type: "track.rename", id: t.id, name });
  if (name === "Bass" || name === "Keys") await app.send({ type: "clip.addMidi", trackId: t.id, start: name === "Bass" ? 0 : 2, length: 4 });
}
const bus = await app.send({ type: "track.add", kind: "bus" });
await app.send({ type: "track.rename", id: bus.id, name: "Reverb" });
await waitFor(async () => (await now()) === "Drums Bass Keys Vox Reverb");
check("the song: Drums Bass Keys Vox Reverb", (await now()) === "Drums Bass Keys Vox Reverb", await now());

// ---- + Track > Folder ------------------------------------------------------------------------------
{
  const button = await app.evaluate(`JSON.stringify([...document.querySelectorAll("button")].find((b) => b.textContent.trim() === "Track")?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  await mouse("mousePressed", button.left + 10, button.top + 8, 1);
  await mouse("mouseReleased", button.left + 10, button.top + 8, 0);
  await sleep(300);
  check("+ Track offers a Folder", await clickMenuItem("Folder"));
}
await waitFor(async () => (await now()).includes("Folder 1"));
check("…which adds Folder 1 at the end", (await now()) === "Drums Bass Keys Vox Reverb Folder 1[]", await now());
const folder = await idOf("Folder 1");
check("…with a folder header (its toggle and track count)",
  (await app.evaluate(`!!document.querySelector('.track-rows[data-track="${folder}"] .folder-toggle') && document.querySelector('.track-rows[data-track="${folder}"] .folder-count')?.textContent === "0"`)) === true);
check("…and its lane says it is empty", /Empty folder/.test(await app.evaluate(`document.querySelector('.lane[data-kind="folder"]')?.textContent ?? ""`)));

// ---- Into the folder: the colour bar's menu -------------------------------------------------------------
const bass = await idOf("Bass");
await pressColourBar(bass);
check("Bass's colour menu offers Move Into Folder 1", await clickMenuItem("Move Into Folder 1"));
await waitFor(async () => (await now()) === "Drums Keys Vox Reverb Folder 1[Bass]");
check("…and Bass goes into it", (await now()) === "Drums Keys Vox Reverb Folder 1[Bass]", await now());
check("…its header indented", (await app.evaluate(`document.querySelector('.track-rows[data-track="${bass}"] .track-header')?.dataset.inFolder`)) === "true");

// The folder to the top: Alt+Up on its name steps over whole top-level tracks.
for (let i = 0; i < 4; i++) {
  await focusName(folder);
  await key("ArrowUp", "ArrowUp", 38, 1);
}
await waitFor(async () => (await now()) === "Folder 1[Bass] Drums Keys Vox Reverb");
check("Alt+Up moves the folder with its track, over top-level tracks", (await now()) === "Folder 1[Bass] Drums Keys Vox Reverb", await now());

// ---- Alt+Up/Down step a track into and out of the folder ----------------------------------------------------
const drums = await idOf("Drums");
await focusName(drums);
await key("ArrowUp", "ArrowUp", 38, 1);
await waitFor(async () => (await now()) === "Folder 1[Bass Drums] Keys Vox Reverb");
check("Alt+Up on the track below a folder puts it in, last", (await now()) === "Folder 1[Bass Drums] Keys Vox Reverb", await now());
await key("ArrowDown", "ArrowDown", 40, 1);
await waitFor(async () => (await now()) === "Folder 1[Bass] Drums Keys Vox Reverb");
check("…and Alt+Down takes it out again (the name kept the keyboard)", (await now()) === "Folder 1[Bass] Drums Keys Vox Reverb", await now());

// ---- Dragging onto the folder's header: into it, first ----------------------------------------------------
const keys = await idOf("Keys");
{
  const header = await rowRect(folder);
  const from = await nameRect(keys);
  const x = from.left + from.width / 2;
  const y0 = from.top + from.height / 2;
  const y1 = header.top + header.height * 0.75; // the folder header's lower half
  await mouse("mousePressed", x, y0, 1);
  for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x, y0 + ((y1 - y0) * i) / 8, 1);
  await sleep(150);
  check("dragging Keys over the folder's lower half shows the line", await app.evaluate(`!!document.querySelector(".track-drop-line")`));
  await shot(app, "1-drag-into-folder");
  await mouse("mouseReleased", x, y1, 0);
  await sleep(500);
}
await waitFor(async () => (await now()) === "Folder 1[Keys Bass] Drums Vox Reverb");
check("…and letting go puts Keys first in the folder", (await now()) === "Folder 1[Keys Bass] Drums Vox Reverb", await now());
check("the folder's count says 2", (await app.evaluate(`document.querySelector('.track-rows[data-track="${folder}"] .folder-count')?.textContent`)) === "2");
check("its lane shows its tracks' clips", (await app.evaluate(`document.querySelectorAll('.lane[data-kind="folder"] .folder-overview-clip').length`)) === 2);
await shot(app, "2-folder");

// ---- Refusals ---------------------------------------------------------------------------------------
const reverb = await idOf("Reverb");
const busIn = await app.send({ type: "track.move", id: reverb, before: "", into: folder });
check("a bus into a folder is refused", !busIn.ok && /Bus/i.test(busIn.error), busIn.error);
const two = await app.send({ type: "track.add", kind: "folder" });
const nested = await app.send({ type: "track.move", id: two.id, before: keys });
check("a folder into a folder is refused", !nested.ok && /folder/i.test(nested.error), nested.error);
await app.send({ type: "track.delete", id: two.id });
check("…and nothing changed", (await now()) === "Folder 1[Keys Bass] Drums Vox Reverb", await now());

// ---- Collapsing ---------------------------------------------------------------------------------------
await app.evaluate(`document.querySelector('.track-rows[data-track="${folder}"] .folder-toggle')?.click(); true`);
await waitFor(async () => (await byName("Folder 1"))?.collapsed === true);
check("the folder's toggle collapses it", (await byName("Folder 1"))?.collapsed === true);
await waitFor(async () => (await headerNames()) === "Folder 1 Drums Vox Reverb");
check("…hiding its tracks' headers", (await headerNames()) === "Folder 1 Drums Vox Reverb", await headerNames());
check("…and their lanes", (await app.evaluate(`document.querySelectorAll(".arrange-lanes > .track-rows").length`)) === 4);
check("…without an undo step", (await state()).undoName !== "Collapse");
await shot(app, "3-collapsed");
await focusName(drums);
await key("ArrowUp", "ArrowUp", 38, 1);
await waitFor(async () => (await now()) === "Drums Folder 1[Keys Bass] Vox Reverb");
check("Alt+Up steps over a collapsed folder", (await now()) === "Drums Folder 1[Keys Bass] Vox Reverb", await now());
await app.evaluate(`document.querySelector('.track-rows[data-track="${folder}"] .folder-toggle')?.click(); true`);
await waitFor(async () => (await headerNames()) === "Drums Folder 1 Keys Bass Vox Reverb");
check("the toggle shows them again", (await headerNames()) === "Drums Folder 1 Keys Bass Vox Reverb", await headerNames());

// ---- Its fader, mute and mixer strip ---------------------------------------------------------------------
await app.send({ type: "track.setVolume", id: folder, db: -6 });
await waitFor(async () => Math.abs(((await byName("Folder 1"))?.volumeDb ?? 0) + 6) < 0.05);
check("the folder's fader sets its volume", Math.abs(((await byName("Folder 1"))?.volumeDb ?? 0) + 6) < 0.05, String((await byName("Folder 1"))?.volumeDb));
await app.evaluate(`document.querySelector('.track-rows[data-track="${folder}"] .toggle-mute')?.click(); true`);
await waitFor(async () => (await byName("Folder 1"))?.mute === true);
check("its M button mutes it", (await byName("Folder 1"))?.mute === true);
await app.send({ type: "track.setMute", id: folder, on: false });
await app.evaluate(`document.activeElement?.blur(); true`);
await key("x", "KeyX", 88);
await waitFor(() => app.evaluate(`!!document.querySelector(".mixer")`));
const strip = await app.evaluate(`[...document.querySelectorAll(".mixer .strip")].find((s) => s.dataset.kind === "folder")?.textContent ?? ""`);
check("the mixer has a folder strip", /Folder 1/.test(strip) && /2 tracks/.test(strip), strip.slice(0, 60));
check("…in the same order as the arrange view", (await app.evaluate(`[...document.querySelectorAll(".mixer .strip .strip-name")].map((s) => s.textContent).join(" ")`)).startsWith("Drums Folder 1 Keys Bass Vox Reverb"));
await shot(app, "4-mixer");

// A VCA (mixing step 4): the strip's VCA button; the level stays, the pan goes, one undo step.
const folderStrip = `[...document.querySelectorAll(".mixer .strip")].find((s) => s.dataset.kind === "folder")`;
await app.evaluate(`${folderStrip}?.querySelector(".toggle-vca")?.click(); true`);
await waitFor(async () => (await byName("Folder 1"))?.vca === true);
check("the strip's VCA button makes the folder a VCA", (await byName("Folder 1"))?.vca === true);
check("…keeping its -6 dB", Math.abs(((await byName("Folder 1"))?.volumeDb ?? 0) + 6) < 0.05, String((await byName("Folder 1"))?.volumeDb));
check("…in one undo step", (await state()).undoName === "Make Folder a VCA", (await state()).undoName);
await waitFor(() => app.evaluate(`/VCA/.test(${folderStrip}?.textContent ?? "")`));
const vcaStrip = await app.evaluate(`${folderStrip}?.textContent ?? ""`);
check("…its strip says VCA and has no pan", /VCA · 2 tracks/.test(vcaStrip) && /No pan/.test(vcaStrip)
  && (await app.evaluate(`!${folderStrip}?.querySelector('input[aria-label^="Pan for"]')`)), vcaStrip.slice(0, 80));
const panned = await app.send({ type: "track.setPan", id: folder, pan: 0.5 });
check("a VCA's pan is refused", !panned.ok && /pan/i.test(panned.error), panned.error);
check("…its volume lane is the VCA fader", (await byName("Folder 1"))?.automation.volume.endsWith("/vca"), (await byName("Folder 1"))?.automation.volume);
await shot(app, "4b-mixer-vca");
await app.send({ type: "edit.undo" });
await waitFor(async () => (await byName("Folder 1"))?.vca === false);
check("undo makes it a summing folder again, at -6 dB", (await byName("Folder 1"))?.vca === false
  && Math.abs(((await byName("Folder 1"))?.volumeDb ?? 0) + 6) < 0.05);

// Faders that move together (mixing step 4): Ctrl+click names to select; a drag is one undo step.
const nameButton = (name) => `[...document.querySelectorAll(".mixer .strip .strip-name")].find((b) => b.textContent === ${JSON.stringify(name)})`;
const ctrlClickName = async (name) => {
  const r = await app.evaluate(`JSON.stringify(${nameButton(name)}?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  await mouse("mousePressed", r.left + r.width / 2, r.top + r.height / 2, 1, 2);
  await mouse("mouseReleased", r.left + r.width / 2, r.top + r.height / 2, 0, 2);
  await sleep(200);
};
await ctrlClickName("Keys");
await ctrlClickName("Bass");
check("Ctrl+click selects strips' names", (await app.evaluate(`[${nameButton("Keys")}, ${nameButton("Bass")}].every((b) => b?.getAttribute("aria-pressed") === "true")`)) === true);
const keysId = await idOf("Keys"), bassId = await idOf("Bass");
await app.send({ type: "track.setVolume", id: keysId, db: 0 });
await app.send({ type: "track.setVolume", id: bassId, db: -6 });
for (const [db, gesture] of [[0, "start"], [-3, "update"], [-6, "update"], [-6, "end"]])
  await app.send({ type: "mixer.moveFaders", ids: [keysId, bassId], id: keysId, db, gesture });
await waitFor(async () => Math.abs(((await byName("Keys"))?.volumeDb ?? 0) + 6) < 0.05);
const keysDb = (await byName("Keys"))?.volumeDb, bassDb = (await byName("Bass"))?.volumeDb;
check("dragging one moves the other by as many dB", Math.abs(keysDb + 6) < 0.05 && Math.abs(bassDb + 12) < 0.1, `Keys ${keysDb}, Bass ${bassDb}`);
check("…in one undo step", (await state()).undoName === "Move Faders", (await state()).undoName);
await app.send({ type: "edit.undo" });
await waitFor(async () => Math.abs((await byName("Keys"))?.volumeDb ?? -1) < 0.05);
check("…which undo takes back for both", Math.abs((await byName("Keys"))?.volumeDb ?? -1) < 0.05
  && Math.abs(((await byName("Bass"))?.volumeDb ?? 0) + 6) < 0.05, `Keys ${(await byName("Keys"))?.volumeDb}, Bass ${(await byName("Bass"))?.volumeDb}`);
await shot(app, "4c-mixer-fader-group");
await app.evaluate(`${nameButton("Keys")}?.click(); true`);
check("a plain click on a name clears the selection", (await app.evaluate(`document.querySelectorAll('.mixer .strip-name[aria-pressed="true"]').length`)) === 0);
await key("x", "KeyX", 88);

// ---- Unpack and delete, each undone --------------------------------------------------------------------
await pressColourBar(folder);
check("the folder's menu offers Unpack Folder", await clickMenuItem("Unpack Folder"));
await waitFor(async () => (await now()) === "Drums Keys Bass Vox Reverb");
check("…which leaves its tracks where it was", (await now()) === "Drums Keys Bass Vox Reverb", await now());
check("…in one undo step", (await state()).undoName === "Unpack Folder", (await state()).undoName);
await app.send({ type: "edit.undo" });
await waitFor(async () => (await now()) === "Drums Folder 1[Keys Bass] Vox Reverb");
check("undo puts the folder back around them", (await now()) === "Drums Folder 1[Keys Bass] Vox Reverb", await now());

await app.evaluate(`document.querySelector('.track-rows[data-track="${folder}"] .track-delete')?.click(); true`);
check("the folder's × asks first", await waitFor(() => app.evaluate(`document.querySelector("dialog.dialog")?.textContent.includes("the 2 tracks in it") ?? false`)));
await app.evaluate(`document.querySelector("dialog.dialog .dialog-button-danger")?.click(); true`);
await waitFor(async () => (await now()) === "Drums Vox Reverb");
check("the folder's × deletes it with its tracks", (await now()) === "Drums Vox Reverb", await now());
await app.send({ type: "edit.undo" });
await waitFor(async () => (await now()) === "Drums Folder 1[Keys Bass] Vox Reverb");
check("…and undo brings them all back", (await now()) === "Drums Folder 1[Keys Bass] Vox Reverb", await now());

// ---- New Folder With This Track ------------------------------------------------------------------------
const vox = await idOf("Vox");
await pressColourBar(vox);
check("a track's menu offers New Folder With This Track", await clickMenuItem("New Folder With This Track"));
await waitFor(async () => (await now()).includes("Folder 2[Vox]"));
check("…which wraps it where it was", (await now()) === "Drums Folder 1[Keys Bass] Folder 2[Vox] Reverb", await now());

// ---- Folder automation -------------------------------------------------------------------------------
const folderState = async () => (await state()).tracks.find((t) => t.id === folder);
const header = `.arrange-headers .track-rows[data-track="${folder}"]`;
check("a folder's header has the automation button", await app.evaluate(`!!document.querySelector('${header} .toggle-automation')`));
await app.evaluate(`document.querySelector('${header} .toggle-automation')?.click(); true`);
await waitFor(async () => (await folderState())?.automation.lanes.some((l) => l.shown));
const fa = (await folderState())?.automation;
check("…which opens its Volume lane", fa?.lanes.length === 1 && fa.lanes[0].shown && fa.lanes[0].key === fa.volume, JSON.stringify(fa?.lanes.map((l) => l.name)));
await waitFor(() => app.evaluate(`!!document.querySelector('${header} .automation-owner')`));
check("…its lane says Folder where a track's lane has the Read/Touch/Latch/Write choice",
  (await app.evaluate(`document.querySelector('${header} .automation-owner')?.textContent ?? ""`)) === "Folder" &&
  !(await app.evaluate(`!!document.querySelector('${header} .automation-mode')`)));
check("…and the lane is drawn in the arrange view", await app.evaluate(`document.querySelectorAll('.automation-lane').length === 1`));
await shot(app, "folders-automation-lane");
const volKey = fa?.volume;
check("a curve on the folder's volume is taken", (await app.send({ type: "automation.setPoints", key: volKey, points: [0, 0.8, 0, 2, 0.3, 0] })).ok);
await waitFor(async () => (await folderState())?.automation.lanes[0]?.points.length === 6);
check("…and shows in the folder's lane", (await folderState())?.automation.lanes[0]?.points.length === 6);
check("the folder's pan can have a lane too",
  (await app.send({ type: "automation.show", trackId: folder, key: fa?.pan, on: true })).ok &&
  (await waitFor(async () => (await folderState())?.automation.lanes.filter((l) => l.shown).length === 2)));
await app.send({ type: "automation.show", trackId: folder, key: fa?.pan, on: false });
check("a track's parameter can't be shown on the folder", !(await app.send({ type: "automation.show", trackId: folder, key: (await byName("Keys"))?.automation.volume, on: true })).ok);

// ---- Save and reopen ----------------------------------------------------------------------------------
await app.send({ type: "folder.setCollapsed", id: folder, on: true });
// Folder 2 a VCA, from its menu.
await pressColourBar(await idOf("Folder 2"));
check("a folder's menu offers VCA Fader", await clickMenuItem("VCA Fader"));
await waitFor(async () => (await byName("Folder 2"))?.vca === true);
check("…which makes it a VCA", (await byName("Folder 2"))?.vca === true);
const before = await now();
const bundle = path.join(scratch, "Folders.label");
fs.rmSync(bundle, { recursive: true, force: true });
check("saved", (await app.send({ type: "project.saveAs", path: bundle })).ok);
const json = JSON.parse(fs.readFileSync(path.join(bundle, "project.json"), "utf8"));
check("project.json is format 11 or later with folder entries", json.version >= 11 && json.tracks.filter((t) => t.kind === "folder").length === 2, `v${json.version}`);
await app.send({ type: "project.new", discardChanges: true });
check("opened again", (await app.send({ type: "project.open", path: bundle })).ok);
await waitFor(async () => (await now()) === before);
check("…with the same folders and tracks", (await now()) === before, `${await now()} vs ${before}`);
// Its fader is -6 dB as the user set it; the live value follows its volume curve, so read the file.
check("…Folder 1 still collapsed, its fader saved at -6 dB", (await byName("Folder 1"))?.collapsed === true
  && Math.abs(json.tracks.find((t) => t.kind === "folder" && t.name === "Folder 1")?.volumeDb + 6) < 0.05);
const reopened = (await byName("Folder 1"))?.automation;
check("…with Folder 1's volume curve and open lane", reopened?.lanes.length === 1 && reopened.lanes[0].shown && reopened.lanes[0].points.length === 6, JSON.stringify(reopened?.lanes));
check("…and Folder 2 still a VCA (saved as one)", (await byName("Folder 2"))?.vca === true
  && json.tracks.find((t) => t.kind === "folder" && t.name === "Folder 2")?.vca === true);
check("project.json keeps the folder's lane", json.tracks.find((t) => t.kind === "folder" && t.name === "Folder 1")?.automation?.lanes?.[0]?.target === "volume");

const stray = await notices();
check("no error notices along the way", !/couldn't|error/i.test(stray), stray);

await app.send({ type: "project.new", discardChanges: true });
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
