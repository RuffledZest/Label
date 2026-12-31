import { fileURLToPath } from "node:url";
// Tapping the tempo (T, or BPM in the transport bar) and the File menu's recent songs.
// Usage: node tap-recent-test.mjs   (expects the app already running with the DevTools port)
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
const fileMenu = async () => {
  const at = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".menus button")].find((b) => b.textContent === "File").getBoundingClientRect())`).then(JSON.parse);
  await press(at.left + 5, at.top + at.height / 2);
  await waitFor(async () => (await menu()).length > 0);
  return (await menu()).map((i) => i.text);
};
const choose = async (name) => {
  const at = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".menu-list .menu-item")].find((b) => b.querySelector(".menu-label").textContent === ${JSON.stringify(name)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (at) await press(at.left + 20, at.top + at.height / 2);
  return !!at;
};
const shown = () => app.evaluate(`document.querySelector(".tempo input").value`);

await app.send({ type: "project.new", discardChanges: true });
await waitFor(async () => (await shown()) === "120");
await app.evaluate(`document.activeElement?.blur()`);

// Taps are timed in the page, so the time each takes to arrive doesn't matter: T's own events, 600 ms apart.
const tapEvery = (ms, n) =>
  app.evaluate(`new Promise((done) => { const start = performance.now(); let i = 0; const next = () => { document.body.dispatchEvent(new KeyboardEvent("keydown", { key: "t", code: "KeyT", bubbles: true, cancelable: true })); if (++i === ${n}) return done(true); setTimeout(next, start + i * ${ms} - performance.now()); }; next(); })`);
const hint = () => app.evaluate(`document.querySelector(".status-doing")?.textContent ?? ""`);
await tapEvery(600, 1);
check("after one tap it says to keep tapping", await waitFor(async () => (await hint()).startsWith("Keep tapping")), await hint());
await shot(app, "tap-hint");
check("...and lets go when no more come", await waitFor(async () => (await hint()) === ""), await hint());
await tapEvery(600, 5);
const while_ = Number(await shown());
check("the tempo box shows the tempo being tapped", Math.abs(while_ - 100) <= 3, String(while_));
check("...before the song has it", (await state()).bpm === 120, String((await state()).bpm));
check("the song takes it once the tapping stops", await waitFor(async () => Math.abs((await state()).bpm - 100) <= 3), String((await state()).bpm));
check("...as one undo step", (await state()).undoName === "Change Tempo");
await app.send({ type: "edit.undo" });
check("...which undo takes back", (await state()).bpm === 120 && (await waitFor(async () => (await shown()) === "120")), await shown());

const tap = await box(".tempo-tap");
const barBefore = JSON.stringify(await box(".tempo-group"));
await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x: tap.left + tap.width / 2, y: tap.top + tap.height / 2, buttons: 0 });
await sleep(150);
await shot(app, "tap-hover");
check("BPM turns into Tap under the pointer without moving anything", JSON.stringify(await box(".tempo-group")) === barBefore);
// About 95 BPM: well away from the song's own 120, which would look like no change.
for (let i = 0; i < 4; i++) {
  await press(tap.left + tap.width / 2, tap.top + tap.height / 2);
  await sleep(600);
}
check("clicking BPM taps too", await waitFor(async () => (await state()).bpm !== 120), String((await state()).bpm));
check("...and doesn't take the focus", await app.evaluate(`document.activeElement === document.body`));

await app.send({ type: "tempo.set", bpm: 120 });
const tempoBox = await box(".tempo input");
await press(tempoBox.left + 5, tempoBox.top + tempoBox.height / 2);
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "a", code: "KeyA", windowsVirtualKeyCode: 65, modifiers: 2, commands: ["selectAll"] });
await app.call("Input.insertText", { text: "90" });
for (let i = 0; i < 4; i++) {
  await press(tap.left + tap.width / 2, tap.top + tap.height / 2);
  await sleep(600);
}
await waitFor(async () => (await state()).bpm !== 120);
await app.evaluate(`document.activeElement?.blur()`);
await sleep(200);
check("tapping wins over a number typed and not entered", (await state()).bpm > 95, String((await state()).bpm));

await app.send({ type: "tempo.set", bpm: 120 });
await sleep(100);
await tapEvery(600, 3);
await app.send({ type: "project.new", discardChanges: true });
await sleep(1500);
check("a tapped tempo doesn't land on the next song", (await state()).bpm === 120 && !(await state()).dirty, String((await state()).bpm));

// Recent songs.
const folder = path.join(scratch, "recent");
fs.rmSync(folder, { recursive: true, force: true });
fs.mkdirSync(folder, { recursive: true });
const save = async (name) => {
  await app.send({ type: "project.new", discardChanges: true });
  const reply = await app.send({ type: "project.saveAs", path: path.join(folder, `${name}.label`) });
  if (!reply.ok) console.log(reply.error);
};
await save("Dawn");
await save("Rain");
await sleep(300);
let items = await fileMenu();
check("the File menu lists the song saved before, not the open one", items.includes("Dawn") && !items.includes("Rain"), items.join(" | "));
await shot(app, "recent-menu");
await choose("Dawn");
check("choosing it opens it", await waitFor(async () => (await state()).name === "Dawn"), (await state()).name);
await sleep(300);
items = await fileMenu();
check("...and the other one is on top now", items[items.indexOf("Open Song from ZIP…") + 1] === "Rain", items.join(" | "));
await key("Escape", "Escape", 27);
fs.renameSync(path.join(folder, "Rain.label"), path.join(folder, "Moved.label"));
await fileMenu();
await choose("Rain");
check("a song that was moved says so", await waitFor(() => app.evaluate(`document.body.textContent.includes("any more")`)));
await fileMenu();
check("...and leaves the list", await waitFor(async () => (await menu()).length > 0 && !(await menu()).some((i) => i.text === "Rain")), (await menu()).map((i) => i.text).join(" | "));
await key("Escape", "Escape", 27);

// Earlier versions: a save keeps the one before it, and opening that leaves the saved song alone.
await save("Ebb");
await app.send({ type: "track.add", kind: "audio" });
await app.send({ type: "project.save" });
const savedText = () => fs.readFileSync(path.join(folder, "Ebb.label", "project.json"), "utf8");
const twoSaves = savedText();
await fileMenu();
await choose("Earlier Versions…");
check("Earlier Versions lists the save before", await waitFor(() => app.evaluate(`document.querySelectorAll(".history-dialog[open] section .history-step").length === 1`)));
await shot(app, "earlier-versions");
const empty = await app.send({ type: "project.hearVersion", id: "now", from: 0 });
check("a version with nothing in it can't be heard, and says so", !empty.ok && /nothing to hear/.test(empty.error), JSON.stringify(empty));
await app.evaluate(`document.querySelector(".history-dialog[open] section .history-step").click()`);
check("...and opens it, as unsaved work", await waitFor(async () => (await state()).tracks.length === 0 && (await state()).dirty && (await state()).name === "Ebb"), JSON.stringify([(await state()).tracks.length, (await state()).dirty]));
check("...with the saved song as it was", savedText() === twoSaves);
const refused = await app.send({ type: "project.openVersion", id: "gone.json", discardChanges: true });
check("...and one that isn't there says so", !refused.ok && /no longer/.test(refused.error), refused.error);
await app.send({ type: "project.save" });

// Hearing versions without opening them: the same part, 12 dB quieter now than as saved before.
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const part = await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 12 });
await app.send({ type: "clip.setNotes", id: part.id, notes: Array.from({ length: 24 }, (_, i) => ({ pitch: 60 + (i % 3) * 4, start: i, length: 0.9, velocity: 100 })) });
await app.send({ type: "project.save" });
await app.send({ type: "track.setVolume", id: keys.id, db: -12 });
await app.send({ type: "project.save" });
await fileMenu();
await choose("Earlier Versions…");
const listens = () => app.evaluate(`JSON.stringify([...document.querySelectorAll(".history-dialog[open] .versions-listen")].map((b) => b.textContent))`).then(JSON.parse);
const listen = (i) => app.evaluate(`document.querySelectorAll(".history-dialog[open] .versions-listen")[${i}].click()`);
check("now and each version can be listened to", await waitFor(async () => (await listens()).length >= 2), (await listens()).join(" | "));
await listen(1);
check("Listen says it is preparing the version", (await listens())[1] === "Preparing…", (await listens()).join(" | "));
check("...then plays it, and can stop it", await waitFor(async () => (await listens())[1] === "Stop", 30000), (await listens()).join(" | "));
await shot(app, "version-heard");
await listen(0);
check("Listen on another plays that one instead", await waitFor(async () => (await listens())[0] === "Stop" && (await listens())[1] === "Listen", 30000), (await listens()).join(" | "));
await listen(1);
check("...and going back to one heard before is at once", await waitFor(async () => (await listens())[1] === "Stop", 1000), (await listens()).join(" | "));
check("the open song is as it was: saved, and not playing", !(await state()).dirty && (await state()).tracks[0].volumeDb === -12);
await listen(1);
check("Stop stops it", (await listens()).every((text) => text === "Listen"), (await listens()).join(" | "));
await key("Escape", "Escape", 27);

// A new version: the next number, with the one before as it was saved.
await save("Tide");
await app.send({ type: "track.add", kind: "audio" });
await fileMenu();
await choose("Save New Version");
check("Save New Version goes on in the next number, saved", await waitFor(async () => (await state()).name === "Tide 2" && !(await state()).dirty), (await state()).name);
const tracksIn = (name) => (fs.readFileSync(path.join(folder, `${name}.label`, "project.json"), "utf8").match(/"kind": *"audio"/g) ?? []).length;
check("...the song before is as it was last saved", tracksIn("Tide") === 0 && tracksIn("Tide 2") === 1, `${tracksIn("Tide")} ${tracksIn("Tide 2")}`);
const again = await app.send({ type: "project.saveVersion" });
check("...and the next one is 3", again.ok && (await state()).name === "Tide 3", (await state()).name);
fs.renameSync(folder, `${folder}-away`);
await app.send({ type: "project.new", discardChanges: true });
await fileMenu();
await choose("Dawn");
await sleep(300);
items = await fileMenu();
check("one on a drive that's out of reach stays", items.includes("Dawn"), items.join(" | "));
await key("Escape", "Escape", 27);
fs.rmSync(`${folder}-away`, { recursive: true, force: true });

await app.send({ type: "project.new", discardChanges: true });
await app.evaluate(`document.querySelector(".notice .notice-close")?.click()`); // it would cover what the next suite clicks
app.close();
console.log(failed ? `\n${failed} failed` : "\nAll passed");
process.exit(failed ? 1 : 0);
