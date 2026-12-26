import { fileURLToPath } from "node:url";
// Muting clips (0) and joining them (Ctrl+J), from the keyboard and the right-click menu.
// Usage: node clip-join-test.mjs   (expects the app already running with the DevTools port)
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
const clipOf = (id) => `.clip[data-clip-id="${id}"]`;
const clips = async (track = 0) => (await state()).tracks[track].clips;
const select = async (...ids) => {
  await app.evaluate(`document.activeElement?.blur()`);
  for (const [i, id] of ids.entries()) {
    const r = await box(clipOf(id));
    const [x, y] = [r.left + r.width / 2, r.top + r.height / 2];
    await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", buttons: 1, clickCount: 1, modifiers: i ? 2 : 0 });
    await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button: "left", buttons: 0, clickCount: 1, modifiers: i ? 2 : 0 });
  }
  return waitFor(async () => (await app.evaluate(`document.querySelectorAll('.clip[data-selected="true"]').length`)) === ids.length);
};
const shown = (id) => app.evaluate(`document.querySelector(${JSON.stringify(clipOf(id))})?.dataset.muted === "true"`);

await app.send({ type: "project.new", discardChanges: true });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const last = await app.send({ type: "track.add", kind: "audio" });
const midi = await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 4 });
await app.send({ type: "clip.setNotes", id: midi.id, notes: [{ pitch: 60, start: 0, length: 1, velocity: 90 }, { pitch: 64, start: 3, length: 2, velocity: 90 }, { pitch: 67, start: 6, length: 1, velocity: 90 }] });
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Drums.wav")], trackId: last.id, start: 0 });
await waitFor(async () => (await clips(1)).length === 1 && (await box(clipOf(midi.id))) !== null);
const audio = (await clips(1))[0];
await sleep(300);

// Mute.
check("a clip is selected", await select(midi.id));
await key("0", "Digit0", 48);
check("0 mutes the selected clip", await waitFor(async () => (await clips())[0].muted === true));
check("...and it looks muted", await waitFor(() => shown(midi.id)));
await shot(app, "clip-muted");
await key("0", "Digit0", 48);
check("0 again unmutes it", await waitFor(async () => (await clips())[0].muted === false));
await app.send({ type: "edit.undo" });
check("undo brings the mute back", (await clips())[0].muted === true, (await state()).redoName);
check("two clips are selected", await select(midi.id, audio.id));
await key("0", "Digit0", 48);
check("one muted of two: both are muted", await waitFor(async () => (await clips())[0].muted && (await clips(1))[0].muted));
await waitFor(async () => (await shown(midi.id)) && (await shown(audio.id))); // the window knows it too: 0 goes by what it shows
await key("0", "Digit0", 48);
check("both muted: both play again", await waitFor(async () => !(await clips())[0].muted && !(await clips(1))[0].muted));

// Join a split MIDI clip from the keyboard.
const right = await app.send({ type: "clip.split", id: midi.id, time: 2 });
await waitFor(async () => (await box(clipOf(right.id))) !== null);
await sleep(200);
check("the two halves are selected", await select(midi.id, right.id));
await key("j", "KeyJ", 74, 2);
check("Ctrl+J joins them", await waitFor(async () => (await clips()).length === 1));
const joined = (await clips())[0];
check("...into the clip it was, the held note whole", joined.notes.map((n) => `${n.pitch}@${n.start}+${n.length}`).join(" ") === "60@0+1 64@3+2 67@6+1" && Math.abs(joined.length - 4) < 1e-6, joined.notes.map((n) => `${n.pitch}@${n.start}+${n.length}`).join(" "));
check("...which stays selected", await waitFor(async () => (await box(`${clipOf(joined.id)}[data-selected="true"]`)) !== null));
await app.send({ type: "edit.undo" });
check("one undo gives both back", (await clips()).length === 2);

// Audio, from the menu.
const half = await app.send({ type: "clip.split", id: audio.id, time: audio.length / 2 });
await waitFor(async () => (await box(clipOf(half.id))) !== null);
await sleep(200);
check("the audio halves are selected", await select(audio.id, half.id));
const at = await box(clipOf(audio.id));
let items = await rightClick(at.left + at.width / 2, at.top + at.height / 2);
const joins = async () => ((items = await menu()), has(items, "Join Clips", "Mute") && !items.find((i) => i.text === "Join Clips").off);
check("the menu offers Join Clips and Mute", await waitFor(joins, 3000), JSON.stringify(items));
await choose("Join Clips");
check("two pieces of one recording join", await waitFor(async () => (await clips(1)).length === 1));
check("...to its full length", Math.abs((await clips(1))[0].length - audio.length) < 1e-6);
await closed();

// What can't be joined says why and changes nothing.
const before = (await state()).undoName;
const refused = await app.send({ type: "clip.join", ids: [midi.id, (await clips(1))[0].id] });
check("clips on two tracks are refused, with the reason", !refused.ok && /same track/.test(refused.error), refused.error);
check("...and leave no undo step", (await state()).undoName === before);

console.log(failed ? `\n${failed} failed` : "\nall passed");
app.close();
process.exit(failed ? 1 : 0);
