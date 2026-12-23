// Slice to Drum Pads: an audio clip's menu puts each hit on a pad of a new drum track, with a clip
// that plays them; the clip is muted, undo takes it all back, and the song keeps the slices.
// Usage: node slice-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "slice");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 8000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const press = async (x, y, button = "left") => {
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button, buttons: button === "right" ? 2 : 1, clickCount: 1 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button, buttons: 0, clickCount: 1 });
};

fs.rmSync(scratch, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });
/** A mono loop with `hits` hits, `gap` seconds apart (16-bit, 48 kHz). */
const loop = (name, hits, gap) => {
  const frames = Math.round(hits * gap * 48000), b = Buffer.alloc(44 + frames * 2);
  b.write("RIFF", 0); b.writeUInt32LE(36 + frames * 2, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22);
  b.writeUInt32LE(48000, 24); b.writeUInt32LE(96000, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(frames * 2, 40);
  for (let i = 0; i < frames; i++) {
    const t = (i / 48000) % gap, hit = Math.floor(i / 48000 / gap);
    b.writeInt16LE(Math.round(20000 * Math.exp(-12 * t) * Math.sin(2 * Math.PI * (200 + 60 * hit) * t)), 44 + i * 2);
  }
  fs.writeFileSync(path.join(scratch, name), b);
  return path.join(scratch, name);
};

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const imported = await app.send({ type: "project.import", paths: [loop("Break.wav", 8, 0.25)], start: 0 });
const id = imported.clipIds[0];
await waitFor(() => app.evaluate(`!!document.querySelector('[data-clip-id="${id}"]')`));

const c = await box(`document.querySelector('[data-clip-id="${id}"]')`);
await press(c.left + 50, c.top + c.height / 2, "right");
const item = `[...document.querySelectorAll("[role^=menuitem]")].find((b) => b.textContent.trim() === "Slice to Drum Pads")`;
check("an audio clip's menu offers it", await waitFor(() => app.evaluate(`!!${item}`)));
await sleep(200); // the menu has opened
await shot(app, "slice-menu");
const at = await box(item);
await press(at.left + 30, at.top + at.height / 2);
check("it adds a drum track", await waitFor(async () => (await state()).tracks.length === 2));

const made = (await state()).tracks[1];
const pads = made.plugins.find((p) => p.pads)?.pads ?? [];
check("with a pad for each of the eight hits", pads.filter((p) => p.own).length === 8 && pads.every((p) => !p.missing), pads.map((p) => p.name).join(", "));
const notes = made.clips[0]?.notes ?? [];
check("a clip plays them in order", notes.length === 8 && notes.every((n, i) => n.pitch === 36 + i && Math.abs(n.start - i * 0.5) < 0.02), notes.map((n) => `${n.pitch}@${n.start.toFixed(2)}`).join(" "));
check("the loop is muted, not removed", (await state()).tracks[0].clips[0]?.muted === true);
check("the window says so", await waitFor(() => app.evaluate(`document.body.textContent.includes("Break is on 8 drum pads of a new track. The clip is muted.")`)));
await shot(app, "slice-done");
await app.send({ type: "edit.undo" });
check("one undo takes it all back", (await state()).tracks.length === 1 && !(await state()).tracks[0].clips[0].muted);
await app.send({ type: "edit.redo" });

// ---- A slice's ends, on its pad ----------------------------------------------------------------------
await waitFor(() => app.evaluate(`document.querySelectorAll(".track-header .track-name").length === 2`));
const click = async (js) => {
  const b = await box(js);
  await press(b.left + b.width / 2, b.top + b.height / 2);
};
await click(`document.querySelectorAll(".track-header .track-name")[1]`);
for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: "d", code: "KeyD", windowsVirtualKeyCode: 68 });
await waitFor(() => app.evaluate(`document.querySelectorAll(".drum-pad").length === 16`));
await sleep(300); // the panel slides in
await click(`document.querySelector('.drum-pad[data-note="38"]')`);
const handle = (name) => `document.querySelector('.pad-part [data-handle="${name}"]')`;
check("a slice's pad shows its part of the file", await waitFor(() => app.evaluate(`!!${handle("start")} && !!${handle("end")}`)));
const part = async () => (await state()).tracks[1].plugins.find((p) => p.pads).pads[2];
check("...with its waveform", await waitFor(async () => (await part()).peaks?.ready), JSON.stringify((await part()).peaks));
await sleep(300);
await shot(app, "slice-part");
check("the card doesn't scroll sideways", await app.evaluate(`(() => { const b = document.querySelector(".pad-part").closest(".effect-card-body"); return b.scrollWidth <= b.clientWidth; })()`));
const was = await part();
const start = await box(handle("start")), wave = await box(`document.querySelector(".pad-part .sampler-region")`);
// Half the part's length is shown on either side, so the whole is twice the part.
const secondsPerPx = (2 * (was.end - was.start)) / wave.width;
const grabX = start.left + start.width / 2, grabY = start.top + 5;
await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x: grabX, y: grabY, button: "left", buttons: 1, clickCount: 1 });
for (const dx of [8, 16, 24]) await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x: grabX + dx, y: grabY, button: "left", buttons: 1 });
check("nothing changes in the song during a drag", (await part()).start === was.start);
await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x: grabX + 24, y: grabY, button: "left", buttons: 0, clickCount: 1 });
check("dragging the start moves it", await waitFor(async () => Math.abs((await part()).start - was.start - 24 * secondsPerPx) < 0.004), `${was.start} -> ${(await part()).start}`);
check("...and leaves the end", (await part()).end === was.end);
await app.send({ type: "edit.undo" });
check("one undo puts it back", (await part()).start === was.start && (await state()).tracks.length === 2);
await app.evaluate(`${handle("end")}.focus()`);
for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: "ArrowRight", code: "ArrowRight", windowsVirtualKeyCode: 39 });
check("an arrow key moves the end by 10 ms", await waitFor(async () => Math.abs((await part()).end - was.end - 0.01) < 1e-6), `${was.end} -> ${(await part()).end}`);
await app.send({ type: "edit.undo" });
const kitId = (await state()).tracks[1].plugins.find((p) => p.pads).id;
const wild = await app.send({ type: "plugin.setPad", id: kitId, note: 38, start: 99, end: 99 });
check("ends outside the file are kept inside it", wild.ok && (await part()).end === 0 && (await part()).start < was.length, JSON.stringify([(await part()).start, (await part()).end]));
await app.send({ type: "edit.undo" });
const none = await app.send({ type: "plugin.setPad", id: kitId, note: 50, start: 0.1 });
check("a kit sound has no part to choose", !none.ok, none.error);
for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });

const bundle = path.join(scratch, "Sliced.label");
const saved = await app.send({ type: "project.saveAs", path: bundle });
await app.send({ type: "project.new", discardChanges: true });
const opened = await app.send({ type: "project.open", path: bundle });
const plain = (list) => list.map(({ peaks, ...p }) => p); // the waveform is ready or not yet
const again = (await state()).tracks[1]?.plugins.find((p) => p.pads)?.pads ?? [];
check("a saved song keeps the slices", saved.ok && opened.ok && JSON.stringify(plain(again)) === JSON.stringify(plain(pads)), saved.error ?? opened.error ?? "");

// More hits than pads.
await app.send({ type: "project.new", discardChanges: true });
const busy = await app.send({ type: "project.import", paths: [loop("Busy.wav", 24, 0.125)], start: 0 });
const sliced = await app.send({ type: "clip.slice", id: busy.clipIds[0] });
check("a busier loop fills the sixteen pads", sliced.ok && sliced.slices === 16 && sliced.hits > 16, JSON.stringify(sliced));

await app.send({ type: "clip.reverse", id: busy.clipIds[0] });
const refused = await app.send({ type: "clip.slice", id: busy.clipIds[0] });
check("a reversed clip says why it can't be", !refused.ok && /Reverse/.test(refused.error ?? ""), refused.error);
await app.send({ type: "project.new", discardChanges: true });
app.close();
