import { fileURLToPath } from "node:url";
// Track order and colour (arranging step 4): dragging a track's header to a new place (the line
// where it lands, Escape to cancel, a click staying a click), Alt+Up/Down, the colour bar's menu
// (colours, Move Up/Down), undo, refusals, the mixer following, and save and reopen.
// Usage: node tracks-test.mjs   (expects the app already running with the DevTools port)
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
const names = (s) => s.tracks.map((t) => t.name).join(" ");
const idOf = async (name) => (await state()).tracks.find((t) => t.name === name)?.id;
const colourOf = async (name) => (await state()).tracks.find((t) => t.name === name)?.colour;
// A track's header on screen (its name button, which a drag starts from).
const header = (id) =>
  app.evaluate(`JSON.stringify(document.querySelector('.track-rows[data-track="${id}"] .track-name')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const rows = (id) =>
  app.evaluate(`JSON.stringify(document.querySelector('.track-rows[data-track="${id}"]')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const headerOrder = () => app.evaluate(`[...document.querySelectorAll(".arrange-headers .track-rows[data-track] .track-name")].map((b) => b.textContent).join(" ")`);
const dropLine = () => app.evaluate(`!!document.querySelector(".track-drop-line")`);
const notices = () => app.evaluate(`document.querySelector('.notice')?.textContent ?? ""`);
const clickMenuItem = (text) =>
  app.evaluate(`(() => { const b = [...document.querySelectorAll(".menu-list .menu-item")].find((i) => i.textContent.trim().startsWith(${JSON.stringify(text)})); b?.click(); return !!b; })()`);
const pressColourBar = async (id) => {
  const r = await app.evaluate(`JSON.stringify(document.querySelector('.track-rows[data-track="${id}"] .track-colour')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  await mouse("mousePressed", r.left + r.width / 2, r.top + r.height / 2, 1);
  await mouse("mouseReleased", r.left + r.width / 2, r.top + r.height / 2, 0);
  await sleep(300);
};
// Presses a header, moves to y in steps, and (unless told not to) lets go.
async function dragHeader(id, toY, { release = true } = {}) {
  const r = await header(id);
  const x = r.left + r.width / 2;
  const y = r.top + r.height / 2;
  await mouse("mousePressed", x, y, 1);
  for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x, y + ((toY - y) * i) / 8, 1);
  await sleep(150);
  if (release) {
    await mouse("mouseReleased", x, toY, 0);
    await sleep(500);
  }
  return { x, y: toY };
}

// ---- A song with three tracks: Drums, Bass, Keys -------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
for (const name of ["Drums", "Bass", "Keys"]) {
  const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
  await app.send({ type: "track.rename", id: t.id, name });
}
await waitFor(async () => (await headerOrder()) === "Drums Bass Keys");
check("the song: Drums, Bass, Keys", names(await state()) === "Drums Bass Keys" && (await headerOrder()) === "Drums Bass Keys", await headerOrder());
const drums = await idOf("Drums");
const bass = await idOf("Bass");
const keys = await idOf("Keys");

// ---- Dragging a header ----------------------------------------------------------------------------
{
  const top = await rows(drums);
  const at = await dragHeader(keys, top.top + 6, { release: false });
  check("while dragging Keys over Drums, a line shows where it lands", await dropLine());
  check("…and Keys's rows dim", (await app.evaluate(`document.querySelector('.track-rows[data-track="${keys}"]')?.dataset.dragging`)) === "true");
  await shot(app, "1-dragging");
  await mouse("mouseReleased", at.x, at.y, 0);
  await sleep(500);
}
await waitFor(async () => names(await state()) === "Keys Drums Bass");
check("letting go puts Keys first", names(await state()) === "Keys Drums Bass", names(await state()));
check("…the headers follow", (await headerOrder()) === "Keys Drums Bass", await headerOrder());
check("…the line is gone", !(await dropLine()));
check("…in one undo step", (await state()).undoName === "Move Track", (await state()).undoName);

{
  const last = await rows(bass);
  await dragHeader(drums, last.bottom - 4);
}
await waitFor(async () => names(await state()) === "Keys Bass Drums");
check("dragging Drums below Bass's middle puts it last", names(await state()) === "Keys Bass Drums", names(await state()));

{
  const r = await header(bass);
  await mouse("mousePressed", r.left + r.width / 2, r.top + r.height / 2, 1);
  await mouse("mouseReleased", r.left + r.width / 2, r.top + r.height / 2, 0);
  await sleep(400);
}
check("a click on a header doesn't move it", names(await state()) === "Keys Bass Drums", names(await state()));

{
  const top = await rows(keys);
  const at = await dragHeader(drums, top.top + 4, { release: false });
  await key("Escape", "Escape", 27);
  check("Escape mid-drag takes the line away", !(await dropLine()));
  await mouse("mouseReleased", at.x, at.y, 0);
  await sleep(500);
  check("…and the track stays where it was", names(await state()) === "Keys Bass Drums", names(await state()));
}

{
  const own = await rows(bass);
  await dragHeader(bass, own.top + 8);
  check("dropping a track where it already is changes nothing", names(await state()) === "Keys Bass Drums" && (await state()).undoName === "Move Track");
}

// ---- Alt+Up / Alt+Down ----------------------------------------------------------------------------
await app.evaluate(`document.querySelector('.track-rows[data-track="${drums}"] .track-name')?.focus(); true`);
await key("ArrowUp", "ArrowUp", 38, 1);
await waitFor(async () => names(await state()) === "Keys Drums Bass");
check("Alt+Up on Drums's name moves it up one", names(await state()) === "Keys Drums Bass", names(await state()));
await app.evaluate(`document.querySelector('.track-rows[data-track="${drums}"] .track-name')?.focus(); true`);
await key("ArrowUp", "ArrowUp", 38, 1);
await waitFor(async () => names(await state()) === "Drums Keys Bass");
await app.evaluate(`document.querySelector('.track-rows[data-track="${drums}"] .track-name')?.focus(); true`);
await key("ArrowUp", "ArrowUp", 38, 1);
check("…and at the top it stays", names(await state()) === "Drums Keys Bass", names(await state()));
await app.evaluate(`document.querySelector('.track-rows[data-track="${keys}"] .track-name')?.focus(); true`);
await key("ArrowDown", "ArrowDown", 40, 1);
await waitFor(async () => names(await state()) === "Drums Bass Keys");
check("Alt+Down on Keys moves it down one", names(await state()) === "Drums Bass Keys", names(await state()));
check("…and Keys's name keeps the keyboard", (await app.evaluate(`document.activeElement?.textContent ?? ""`)) === "Keys", await app.evaluate(`document.activeElement?.className ?? ""`));
await key("ArrowUp", "ArrowUp", 38, 1);
await waitFor(async () => names(await state()) === "Drums Keys Bass");
await key("ArrowUp", "ArrowUp", 38, 1);
await waitFor(async () => names(await state()) === "Keys Drums Bass");
check("Alt+Up twice more, without clicking again, takes it to the top", names(await state()) === "Keys Drums Bass", names(await state()));
await key("ArrowDown", "ArrowDown", 40, 1);
await waitFor(async () => names(await state()) === "Drums Keys Bass");
await key("ArrowDown", "ArrowDown", 40, 1);
await waitFor(async () => names(await state()) === "Drums Bass Keys");
check("…and Alt+Down twice back to the bottom", names(await state()) === "Drums Bass Keys", names(await state()));

await app.send({ type: "edit.undo" });
await waitFor(async () => names(await state()) === "Drums Keys Bass");
check("undo puts the last move back", names(await state()) === "Drums Keys Bass", names(await state()));
await app.send({ type: "edit.redo" });
await waitFor(async () => names(await state()) === "Drums Bass Keys");

{
  // Mid-press, the window loses focus (Alt+Tab, another app's window): the press is over, so
  // moving on and letting go later doesn't drag the track.
  const was = names(await state());
  const r = await header(keys);
  const x = r.left + 10;
  const y = r.top + r.height / 2;
  await mouse("mousePressed", x, y, 1);
  await mouse("mouseMoved", x, y + 2, 1);
  await app.evaluate(`window.dispatchEvent(new Event("blur")); true`);
  await mouse("mouseMoved", x, y + 60, 1);
  await mouse("mouseMoved", x, y - 80, 1);
  await sleep(200);
  check("a press cut short by the window losing focus doesn't drag", !(await dropLine()));
  await mouse("mouseReleased", x, y - 80, 0);
  await sleep(400);
  check("…and letting go moves nothing", names(await state()) === was, `${names(await state())} (was ${was})`);
}

// ---- The colour bar's menu ------------------------------------------------------------------------
const bassColour = await colourOf("Bass");
await pressColourBar(bass);
check("pressing Bass's colour bar opens its menu", await app.evaluate(`!!document.querySelector(".menu-list")`));
check("…with the 8 colours, its own ticked",
  (await app.evaluate(`[...document.querySelectorAll(".menu-list .menu-swatch")].length`)) === 8 &&
  (await app.evaluate(`document.querySelector(".menu-list [aria-checked='true'] .menu-swatch")?.style.background ?? ""`)) !== "");
await shot(app, "2-colour-menu");
check("picking Purple colours Bass purple", await clickMenuItem("Purple"));
await waitFor(async () => (await colourOf("Bass")) === "#b07cf0");
check("…in the state", (await colourOf("Bass")) === "#b07cf0", `${await colourOf("Bass")} (was ${bassColour})`);
check("…and on its header", (await app.evaluate(`document.querySelector('.track-rows[data-track="${bass}"] .track-header')?.style.getPropertyValue("--track-colour")`)) === "#b07cf0");
check("…in one undo step", (await state()).undoName === "Change Track Colour", (await state()).undoName);

await pressColourBar(keys);
check("the menu's Move Up moves Keys above Bass", await clickMenuItem("Move Up"));
await waitFor(async () => names(await state()) === "Drums Keys Bass");
check("…to Drums Keys Bass", names(await state()) === "Drums Keys Bass", names(await state()));
await pressColourBar(drums);
check("…and on the first track Move Up is greyed out",
  (await app.evaluate(`[...document.querySelectorAll(".menu-list .menu-item")].find((i) => i.textContent.startsWith("Move Up"))?.disabled`)) === true);
await key("Escape", "Escape", 27);

// ---- Refusals ------------------------------------------------------------------------------------
const badColour = await app.send({ type: "track.setColour", id: bass, colour: "red" });
check("a colour that isn't #rrggbb is refused", !badColour.ok && /rrggbb/.test(badColour.error), badColour.error);
const gone = await app.send({ type: "track.move", id: bass, before: "12345" });
check("moving in front of a track that doesn't exist is refused", !gone.ok, gone.error);
check("…and neither changed anything", names(await state()) === "Drums Keys Bass" && (await colourOf("Bass")) === "#b07cf0");

// ---- The mixer follows -------------------------------------------------------------------------------
await app.evaluate(`document.activeElement?.blur(); true`);
await key("x", "KeyX", 88);
await waitFor(() => app.evaluate(`!!document.querySelector(".mixer")`));
const strips = await app.evaluate(`[...document.querySelectorAll(".mixer .strip .strip-name")].map((s) => s.textContent).join(" ")`);
check("the mixer's strips are in the same order", strips.startsWith("Drums Keys Bass"), strips);
await shot(app, "3-mixer");
await key("x", "KeyX", 88);

// ---- Save and reopen ------------------------------------------------------------------------------
const bundle = path.join(scratch, "Tracks.label");
fs.rmSync(bundle, { recursive: true, force: true });
check("saved", (await app.send({ type: "project.saveAs", path: bundle })).ok);
await app.send({ type: "project.new", discardChanges: true });
check("opened again", (await app.send({ type: "project.open", path: bundle })).ok);
await waitFor(async () => names(await state()) === "Drums Keys Bass");
check("…with the same order", names(await state()) === "Drums Keys Bass", names(await state()));
check("…and Bass still purple", (await colourOf("Bass")) === "#b07cf0", await colourOf("Bass"));

// ---- Keys for the current track -------------------------------------------------------------------------
{
  const bass = async () => (await state()).tracks.find((t) => t.name === "Bass");
  const r = await header(await idOf("Bass"));
  await mouse("mousePressed", r.left + r.width / 2, r.top + r.height / 2, 1);
  await mouse("mouseReleased", r.left + r.width / 2, r.top + r.height / 2, 0);
  await sleep(250);
  await key("S", "KeyS", 83, 8);
  check("Shift+S solos the current track", (await bass()).solo === true);
  await key("S", "KeyS", 83, 8);
  await key("M", "KeyM", 77, 8);
  check("...and again stops; Shift+M mutes it", (await bass()).solo === false && (await bass()).mute === true);
  await key("M", "KeyM", 77, 8);
  await key("p", "KeyP", 80);
  check("P with no notes open says where the pitch pen is", (await notices()).includes("double-click a vocal clip"), await notices());
}

// ---- The Delete key on a track --------------------------------------------------------------------------
{
  const press = async (id) => {
    const r = await header(id);
    await mouse("mousePressed", r.left + r.width / 2, r.top + r.height / 2, 1);
    await mouse("mouseReleased", r.left + r.width / 2, r.top + r.height / 2, 0);
    await sleep(250);
  };
  const question = () => app.evaluate(`document.querySelector("dialog.dialog")?.textContent ?? ""`);
  const answer = async (label) => {
    await app.evaluate(`[...document.querySelectorAll("dialog.dialog .dialog-actions button")].find((b) => b.textContent === ${JSON.stringify(label)})?.click(); true`);
    await sleep(400);
  };
  const [keysId, bassId, drumsId] = [await idOf("Keys"), await idOf("Bass"), await idOf("Drums")];
  const part = await app.send({ type: "clip.addMidi", trackId: keysId, start: 0, length: 4 });
  const other = await app.send({ type: "clip.addMidi", trackId: drumsId, start: 0, length: 4 });
  await waitFor(() => app.evaluate(`!!document.querySelector('[data-clip-id="${other.id}"]')`));
  const clipAt = async (id) => {
    const r = JSON.parse(await app.evaluate(`JSON.stringify(document.querySelector('[data-clip-id="${id}"]').getBoundingClientRect())`));
    await mouse("mousePressed", r.left + 30, r.top + 30, 1);
    await mouse("mouseReleased", r.left + 30, r.top + 30, 0);
    await sleep(250);
  };
  await clipAt(other.id); // a clip on another track stays selected
  await press(keysId);
  await key("Delete", "Delete", 46);
  check("Delete on a track with a clip asks first", (await question()).includes("Delete “Keys”?"), await question());
  await shot(app, "delete-track");
  await answer("Cancel");
  check("Cancel keeps the track and the clip selected elsewhere", names(await state()) === "Drums Keys Bass" && (await state()).tracks[0].clips.length === 1, names(await state()));
  await key("Delete", "Delete", 46);
  await answer("Delete Track");
  await waitFor(async () => names(await state()) === "Drums Bass");
  check("Delete Track deletes it, and no clip elsewhere", names(await state()) === "Drums Bass" && (await state()).tracks[0].clips.length === 1, names(await state()));
  await key("z", "KeyZ", 90, 2);
  await waitFor(async () => names(await state()) === "Drums Keys Bass");
  check("Ctrl+Z brings it back with its clip", (await state()).tracks[1]?.clips[0]?.id === part.id, names(await state()));
  await press(bassId);
  await key("Delete", "Delete", 46);
  await waitFor(async () => names(await state()) === "Drums Keys");
  check("an empty track goes without a question", names(await state()) === "Drums Keys" && (await question()) === "", names(await state()));

  // Held a little long, or pressed twice, on an empty track, with a clip still selected elsewhere.
  const clipsOnDrums = async () => (await state()).tracks[0].clips.length;
  const down = (autoRepeat) => app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Delete", code: "Delete", windowsVirtualKeyCode: 46, autoRepeat });
  await app.send({ type: "track.add", kind: "instrument", name: "Spare" });
  await waitFor(async () => (await state()).tracks.length === 3);
  const spare = (await state()).tracks[2];
  await waitFor(() => header(spare.id));
  await clipAt(other.id);
  await press(spare.id);
  await down(false);
  await waitFor(async () => (await state()).tracks.length === 2);
  for (let i = 0; i < 5; i++) { await down(true); await sleep(60); }
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Delete", code: "Delete", windowsVirtualKeyCode: 46 });
  await sleep(300);
  check("Delete held on an empty track deletes no clip elsewhere", (await state()).tracks.length === 2 && (await clipsOnDrums()) === 1, `${names(await state())}, ${await clipsOnDrums()} clips`);
  await key("Delete", "Delete", 46);
  check("...nor does a second press", (await clipsOnDrums()) === 1);

  // Notes chosen with the keyboard after a header was pressed: Delete is about the notes.
  await app.send({ type: "clip.setNotes", id: part.id, notes: [{ pitch: 60, start: 0, length: 1, velocity: 100 }, { pitch: 64, start: 1, length: 1, velocity: 100 }] });
  await sleep(300);
  const at = JSON.parse(await app.evaluate(`JSON.stringify(document.querySelector('[data-clip-id="${part.id}"]').getBoundingClientRect())`));
  for (const clickCount of [1, 2]) for (const type of ["mousePressed", "mouseReleased"])
    await app.call("Input.dispatchMouseEvent", { type, x: at.left + 40, y: at.top + 30, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount });
  check("the clip's notes open", await waitFor(() => app.evaluate(`!!document.querySelector(".piano-roll")`)));
  await press(keysId);
  await key("a", "KeyA", 65, 2);
  await key("Delete", "Delete", 46);
  const left = (await state()).tracks.find((x) => x.id === keysId);
  check("Ctrl+A in the notes, then Delete: the notes go, the track stays", left?.clips[0]?.notes.length === 0 && (await question()) === "", `${left?.clips[0]?.notes.length} notes, ${await question()}`);
  await app.evaluate(`document.querySelector(".piano-roll")?.focus(); true`);
  await key("Escape", "Escape", 27);
  await key("Escape", "Escape", 27);

  await clipAt(other.id);
  await key("Delete", "Delete", 46);
  await waitFor(async () => (await state()).tracks[0].clips.length === 0);
  check("with a clip pressed last, Delete deletes the clip", names(await state()) === "Drums Keys" && (await state()).tracks[0].clips.length === 0 && (await question()) === "", names(await state()));
}

const stray = await notices();
check("no error notices along the way", !/couldn't|error/i.test(stray), stray);

await app.send({ type: "project.new", discardChanges: true });
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
