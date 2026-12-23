import { fileURLToPath } from "node:url";
// Right-click menus on tracks, clips and empty space, and what is new in them: Duplicate Track,
// renaming a clip, and pasting or adding a marker where the pointer is.
// Usage: node menus-test.mjs   (expects the app already running with the DevTools port)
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
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 50) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};
const press = async (x, y, button = "left") => {
  const buttons = button === "right" ? 2 : 1;
  await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y, buttons: 0 });
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button, buttons, clickCount: 1 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button, buttons: 0, clickCount: 1 });
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
};
const box = (selector) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(selector)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const middle = (r) => [r.left + Math.min(60, r.width / 2), r.top + r.height / 2];
const menu = () => app.evaluate(`JSON.stringify([...document.querySelectorAll(".menu-list .menu-item")].map((b) => ({ text: b.querySelector(".menu-label").textContent, off: b.disabled })))`).then(JSON.parse);
const has = (items, ...names) => names.every((n) => items.some((i) => i.text === n));
const closed = () => waitFor(async () => (await menu()).length === 0);
const rightClick = async (x, y) => {
  await press(x, y, "right");
  await waitFor(async () => (await menu()).length > 0);
  return menu();
};
const choose = async (name) => {
  const at = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".menu-list .menu-item")].find((b) => b.querySelector(".menu-label").textContent === ${JSON.stringify(name)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (!at) return false;
  await press(at.left + 20, at.top + at.height / 2);
  return true;
};
const names = async () => (await state()).tracks.map((t) => t.name).join(", ");
const header = (id) => `.track-rows[data-track="${id}"] .track-name`;
const clipOf = (id) => `.clip[data-clip-id="${id}"]`;

await app.send({ type: "project.new", discardChanges: true });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
await app.send({ type: "track.rename", id: keys.id, name: "Chords" });
const last = await app.send({ type: "track.add", kind: "audio" });
await app.send({ type: "track.rename", id: last.id, name: "Loop" });
const clip = await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 4 });
await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 60, start: 0, length: 1, velocity: 90 }] });
const wav = path.join(scratch, "media", "Drums.wav"); // written by run-all.mjs
await app.send({ type: "project.import", paths: [wav], trackId: last.id, start: 0 });
await waitFor(async () => (await state()).tracks[1].clips.length === 1 && (await box(clipOf(clip.id))) !== null);
const audio = (await state()).tracks[1].clips[0].id;
await sleep(300);

// A track's header.
let items = await rightClick(...middle(await box(header(keys.id))));
check("right-clicking a track's header opens its menu", has(items, "Rename", "Delete Track", "Duplicate Track", "Move Down", "Freeze Track"), items.map((i) => i.text).slice(0, 6).join(" | "));
await shot(app, "menus-track");
check("one menu at a time", (await app.evaluate(`document.querySelectorAll(".menu-list").length`)) === 1);
await choose("Duplicate Track");
check("Duplicate Track puts the copy right below", await waitFor(async () => (await names()) === "Chords, Chords 2, Loop"), await names());
let copy = (await state()).tracks[1];
check("...with its clip and notes", copy.clips.length === 1 && copy.clips[0].notes?.length === 1 && copy.clips[0].id !== clip.id);
check("...and it becomes the current track", await waitFor(() => app.evaluate(`document.querySelector('.track-rows[data-track="${copy.id}"] .track-header')?.dataset.current === "true"`)));
await app.send({ type: "edit.undo" });
check("one undo takes the copy away", (await names()) === "Chords, Loop", await names());
await sleep(300);

await rightClick(...middle(await box(header(last.id))));
await choose("Rename");
await waitFor(() => app.evaluate(`document.activeElement?.classList.contains("track-rename") ?? false`));
await app.call("Input.insertText", { text: "Break" });
await key("Enter", "Enter", 13);
check("Rename on the menu types the track's name in place", await waitFor(async () => (await names()) === "Chords, Break"), await names());

// Escape, and a press outside.
await rightClick(...middle(await box(header(keys.id))));
await key("Escape", "Escape", 27);
check("Escape closes the menu", await closed());
await rightClick(...middle(await box(header(keys.id))));
const besideMenu = await box(clipOf(clip.id)); // its right end: the open menu lies over its left
const elsewhere = await rightClick(besideMenu.right - 20, besideMenu.top + besideMenu.height / 2);
check("a right-click elsewhere opens that menu instead", has(elsewhere, "Edit Notes", "Rename", "Cut", "Copy", "Duplicate", "Delete") && !has(elsewhere, "Duplicate Track"));

// A clip.
check("...and selects the clip", (await box(`${clipOf(clip.id)}[data-selected="true"]`)) !== null);
check("Split at Playhead is off with the playhead outside", elsewhere.find((i) => i.text === "Split at Playhead")?.off === true);
await choose("Rename");
await waitFor(() => app.evaluate(`document.activeElement?.classList.contains("clip-rename") ?? false`));
await app.call("Input.insertText", { text: "Verse chords" });
await shot(app, "menus-clip-rename");
await key("Enter", "Enter", 13);
check("a clip is renamed in place", await waitFor(async () => (await state()).tracks[0].clips[0].name === "Verse chords"), (await state()).tracks[0].clips[0].name);
await app.send({ type: "edit.undo" });
check("...as one undo step", (await state()).tracks[0].clips[0].name !== "Verse chords");
await app.send({ type: "edit.redo" });
check("a clip needs a name", !(await app.send({ type: "clip.rename", id: clip.id, name: "  " })).ok);
await sleep(200);

items = await rightClick(...middle(await box(clipOf(audio))));
check("an audio clip's menu has its own tools too", has(items, "Normalize", "Reverse", "Cut", "Delete"), items.map((i) => i.text).join(" | "));
await shot(app, "menus-audio-clip");
await choose("Reverse");
check("...and they work", await waitFor(async () => (await state()).tracks[1].clips[0].reversed === true));

// Two selected clips: the menu is about both.
await app.evaluate(`document.activeElement?.blur()`);
await key("a", "KeyA", 65, 2);
await waitFor(async () => (await app.evaluate(`document.querySelectorAll('.clip[data-selected="true"]').length`)) === 2);
items = await rightClick(...middle(await box(clipOf(clip.id))));
check("several selected clips stay selected, without the one-clip items", !has(items, "Rename") && has(items, "Copy") && (await app.evaluate(`document.querySelectorAll('.clip[data-selected="true"]').length`)) === 2);
await key("Escape", "Escape", 27);
await closed();
await press(...middle(await box(clipOf(clip.id))));
await sleep(150);
await rightClick(...middle(await box(clipOf(clip.id))));
await choose("Copy");
await waitFor(async () => (await state()).canPaste);
await closed();
await sleep(200);

// Empty space on a track, right of the clips.
const lane = await box(`.lane[data-kind="instrument"]`);
const c = await box(clipOf(clip.id));
const x = c.right + 90;
const y = lane.top + lane.height / 2;
items = await rightClick(x, y);
check("empty space offers what can go there", has(items, "Add MIDI Clip Here", "Paste Here", "Add Marker Here", "Select All Clips") && !items.find((i) => i.text === "Paste Here").off);
await shot(app, "menus-lane");
await choose("Paste Here");
await waitFor(async () => (await state()).tracks[0].clips.length === 2);
const pxPerSecond = c.width / 4;
const wanted = (x - lane.left) / pxPerSecond;
// Snapped to the nearest grid line: at most a bar apart (2 s at 120), by the window's width.
const halfStep = 1.01;
const pasted = (await state()).tracks[0].clips.find((k) => k.id !== clip.id);
check("Paste Here pastes by the pointer", !!pasted && Math.abs(pasted.start - wanted) <= halfStep, `${pasted?.start} for ${wanted.toFixed(2)}`);
await app.send({ type: "edit.undo" });
await sleep(300);
await rightClick(x, y);
await choose("Add Marker Here");
await waitFor(async () => (await state()).markers?.length === 1);
const beats = (await state()).markers?.[0]?.beat;
check("Add Marker Here puts it by the pointer", Math.abs(beats * (60 / (await state()).bpm) - wanted) <= halfStep, `beat ${beats}`);
await rightClick(x, y);
await choose("Add MIDI Clip Here");
check("Add MIDI Clip Here makes one", await waitFor(async () => (await state()).tracks[0].clips.length === 2));
const made = (await state()).tracks[0].clips.find((k) => k.id !== clip.id);
check("...in the bar the pointer is in", made.start <= wanted && wanted < made.start + made.length, `${made.start} for ${wanted.toFixed(2)}`);
await app.send({ type: "edit.undo" });
// Copied with the playhead at 0, Ctrl+V there goes after the clip; Paste Here means there.
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "clip.copy", ids: [clip.id] });
const there = await app.send({ type: "clip.paste", trackId: keys.id, start: 0, exact: true });
check("Paste Here at the playhead isn't moved after the clip", (await state()).tracks[0].clips.find((k) => k.id === there.id)?.start === 0);

// The ruler: loop the bar under the pointer, end the song there; below the tracks: a new track.
const ruler = await box(".arrange-ruler .ruler");
const secondBar = lane.left + 2.7 * (c.width / 4); // the clip is 4 s long
await rightClick(secondBar, ruler.top + ruler.height - 6);
check("the ruler has a menu", has(await menu(), "Play From Here", "Add Marker Here", "Loop This Bar"));
await choose("Loop This Bar");
check("Loop This Bar puts the range around it", await waitFor(async () => (await state()).range?.start === 2 && (await state()).range?.end === 4 && (await state()).loop), JSON.stringify((await state()).range));
await rightClick(secondBar, ruler.top + ruler.height - 6);
await choose("Remove Range");
check("Remove Range removes it", await waitFor(async () => !(await state()).range));
await rightClick(secondBar, ruler.top + ruler.height - 6);
await choose("End the Song Here");
check("End the Song Here moves its end", await waitFor(async () => !(await state()).endAuto && Math.abs((await state()).end - 2.7) <= halfStep), String((await state()).end));
await rightClick(secondBar, ruler.top + ruler.height - 6);
await choose("End After the Last Clip");
check("...and End After the Last Clip puts it back", await waitFor(async () => (await state()).endAuto));
const below = await box(".arrange-footer");
const count = (await state()).tracks.length;
for (let n = 1; n <= 2; n++) {
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x: lane.left + 200, y: below.top + 90, button: "left", buttons: 1, clickCount: n });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x: lane.left + 200, y: below.top + 90, button: "left", buttons: 0, clickCount: n });
}
await waitFor(async () => (await menu()).length > 0);
await choose("Audio Track");
check("a double-click below the tracks adds one", await waitFor(async () => (await state()).tracks.length === count + 1));
await app.send({ type: "edit.undo" });

// The keyboard's menu key, and focus going back.
await app.evaluate(`document.querySelector(${JSON.stringify(header(keys.id))}).focus()`);
await key("F10", "F10", 121, 8);
if (await waitFor(async () => (await menu()).length > 0, 1000)) {
  await key("Escape", "Escape", 27);
  await closed();
  check("Shift+F10 opens the focused track's menu, and Escape gives focus back", await app.evaluate(`document.activeElement === document.querySelector(${JSON.stringify(header(keys.id))})`));
} else {
  // The window's own handling of the key isn't always reached through DevTools: send what it sends.
  await app.evaluate(`document.querySelector(${JSON.stringify(header(keys.id))}).dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true, button: 0 }))`);
  await waitFor(async () => (await menu()).length > 0);
  await key("Escape", "Escape", 27);
  await closed();
  check("the menu key's event opens the focused track's menu, and Escape gives focus back", await app.evaluate(`document.activeElement === document.querySelector(${JSON.stringify(header(keys.id))})`));
}

// A menu near the window's bottom right stays inside it.
const size = JSON.parse(await app.evaluate(`JSON.stringify([innerWidth, innerHeight])`));
await rightClick(Math.min(size[0] - 12, lane.right - 12), y);
const list = await box(".menu-list");
check("a menu at the window's edge stays inside it", !!list && list.right <= size[0] && list.bottom <= size[1] && list.left >= 0, list && `${Math.round(list.left)}-${Math.round(list.right)} of ${size[0]}`);
await key("Escape", "Escape", 27);

await app.send({ type: "project.new", discardChanges: true });
app.close();
console.log(failed ? `\n${failed} failed` : "\nAll passed");
process.exit(failed ? 1 : 0);
