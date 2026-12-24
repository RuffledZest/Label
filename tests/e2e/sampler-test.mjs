// The sampler: a new one asks for a sound, one from the browser plays at its notes' pitch, the
// waveform's handles, the loop, undo, the export and reopening.
// Usage: node sampler-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "sampler");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount: 1 });
const click = async (js) => {
  const b = await box(js);
  if (!b) throw new Error(`Nothing to click: ${js}`);
  await mouse("mousePressed", b.left + b.width / 2, b.top + b.height / 2);
  await mouse("mouseReleased", b.left + b.width / 2, b.top + b.height / 2);
};
const key = async (k, code, vk) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk });
};
const one = (s) => `document.querySelector(${JSON.stringify(s)})`;
const near = (a, b, by) => Math.abs(a - b) <= by;

fs.rmSync(scratch, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });
/** Two seconds that fade (mono, 16-bit, 48 kHz), 240 Hz. */
const file = path.join(scratch, "My Tone.wav");
{
  const frames = 96000, b = Buffer.alloc(44 + frames * 2);
  b.write("RIFF", 0); b.writeUInt32LE(36 + frames * 2, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22);
  b.writeUInt32LE(48000, 24); b.writeUInt32LE(96000, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(frames * 2, 40);
  for (let i = 0; i < frames; i++) b.writeInt16LE(Math.round((0.6 - (0.3 * i) / frames) * 32767 * Math.sin((2 * Math.PI * 240 * i) / 48000)), 44 + i * 2);
  fs.writeFileSync(file, b);
}

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const track = await app.send({ type: "track.add", kind: "instrument", preset: "sampler" });
const plugin = async () => (await state()).tracks[0].plugins[0];
const sound = async () => (await plugin()).sound;
const id = (await plugin()).id;
const clip = await app.send({ type: "clip.addMidi", trackId: track.id, start: 0, length: 4 });
await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 60, start: 0, length: 1, velocity: 127 }, { pitch: 72, start: 2, length: 1, velocity: 127 }] });
check("a new sampler has no sound", (await sound()).loaded === false && (await plugin()).name === "Sampler", JSON.stringify(await sound()));

await waitFor(() => app.evaluate(`!!${one(".track-header .track-name")}`));
await click(one(".track-header .track-name"));
await key("d", "KeyD", 68);
check("its card asks for one", await waitFor(() => app.evaluate(`!!${one(".sampler-wave p")} && ${one(".sampler-wave p")}.textContent.startsWith("Drop a sound here")`)));
await sleep(300); // the panel slides in
await shot(app, "sampler-empty");

// ---- A sound from the browser ----------------------------------------------------------------------
const browserWas = (await app.send({ type: "browser.get" })).state;
await app.send({ type: "browser.addFolder", path: scratch });
if (!browserWas.open) await app.evaluate(`document.activeElement?.blur()`).then(() => key("b", "KeyB", 66));
const row = (name) => `[...document.querySelectorAll(".browser-row")].find((r) => r.querySelector(".browser-name").textContent === ${JSON.stringify(name)})`;
if (!(await waitFor(() => app.evaluate(`!!${row("My Tone.wav")}`), 500))) {
  await waitFor(() => app.evaluate(`!!${row("sampler")}`));
  await click(row("sampler"));
}
await waitFor(() => app.evaluate(`!!${row("My Tone.wav")}`));
const marked = await app.evaluate(`(async () => {
  const from = ${row("My Tone.wav")}, over = ${one(".sampler-wave")}, at = { bubbles: true, cancelable: true, dataTransfer: new DataTransfer() };
  from.dispatchEvent(new DragEvent("dragstart", at));
  over.dispatchEvent(new DragEvent("dragover", at));
  await new Promise((r) => setTimeout(r, 100));
  const marked = over.hasAttribute("data-over");
  over.dispatchEvent(new DragEvent("drop", at));
  from.dispatchEvent(new DragEvent("dragend", at));
  return marked;
})()`);
check("a sound dragged over it marks it", marked);
check("dropped, it is the sampler's", await waitFor(async () => (await sound()).loaded), JSON.stringify(await sound()));
check("...with its name and length", (await sound()).name === "My Tone" && near((await sound()).length, 2, 0.001));
check("its waveform is drawn", await waitFor(() => app.evaluate(`(() => {
  const c = ${one(".sampler-region canvas")};
  return !!c && c.width > 50 && c.getContext("2d").getImageData(0, 0, c.width, c.height).data.some((v) => v > 0);
})()`)));
check("the card has no sideways scroll", await app.evaluate(`(() => { const b = ${one(".sampler")}.closest(".effect-card-body"); return b.scrollWidth <= b.clientWidth; })()`));

check("every control is in sight", await app.evaluate(`(() => { const b = ${one(".sampler")}.closest(".effect-card-body"); return b.scrollHeight <= b.clientHeight + 1; })()`));
await shot(app, "sampler");

const exported = async (name) => {
  const out = path.join(scratch, name);
  const r = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
  if (!r.ok) return { peak: () => NaN, hz: () => NaN };
  const buf = fs.readFileSync(out), data = buf.indexOf("data") + 8;
  const at = (i) => (data + i * 6 + 3 <= buf.length ? buf.readIntLE(data + i * 6, 3) / 8388608 : 0);
  const each = (from, to, fn) => { for (let i = Math.round(from * 48000); i < Math.round(to * 48000); i++) fn(i); };
  return {
    peak: (from, to) => { let p = 0; each(from, to, (i) => (p = Math.max(p, Math.abs(at(i))))); return p; },
    hz: (from, to) => { let n = 0; each(from, to, (i) => (n += at(i - 1) < 0 && at(i) >= 0 ? 1 : 0)); return n / (to - from); },
  };
};
let out = await exported("whole.wav");
check("its root note plays it as recorded, an octave up twice as high", near(out.hz(0.05, 0.45), 240, 5) && near(out.hz(1.05, 1.45), 480, 8), `${out.hz(0.05, 0.45)} ${out.hz(1.05, 1.45)}`);
check("notes end where they end", out.peak(0.1, 0.4) > 0.1 && out.peak(0.8, 0.98) < 0.001, `${out.peak(0.1, 0.4)} ${out.peak(0.8, 0.98)}`);

// ---- The part that plays -----------------------------------------------------------------------------
const handle = (name) => one(`.sampler-handle[data-handle="${name}"]`);
const drag = async (name, seconds) => {
  const h = await box(handle(name)), w = await box(one(".sampler-region"));
  const x = h.left + h.width / 2, y = name.startsWith("loop") ? h.bottom - 6 : h.top + 6;
  await mouse("mousePressed", x, y);
  const to = w.left + (seconds / 2) * w.width;
  for (const part of [0.3, 0.7, 1]) await mouse("mouseMoved", x + (to - x) * part, y);
  await mouse("mouseReleased", to, y);
};
await drag("start", 0.5);
check("the start handle sets where it begins", await waitFor(async () => near((await sound()).start, 0.5, 0.02)), `${(await sound()).start}`);
await drag("end", 1);
check("...and the end handle where it ends", await waitFor(async () => near((await sound()).end, 1, 0.02)), `${(await sound()).end}`);
await app.send({ type: "edit.undo" });
check("each drag is one undo step", await waitFor(async () => (await sound()).end === 0 && near((await sound()).start, 0.5, 0.02)), JSON.stringify(await sound()));
await app.evaluate(`${handle("start")}.focus()`);
const was = (await sound()).start;
await key("ArrowRight", "ArrowRight", 39);
check("an arrow key moves a handle by 10 ms", await waitFor(async () => near((await sound()).start, was + 0.01, 0.0005)), `${was} ${(await sound()).start}`);

// ---- A loop ------------------------------------------------------------------------------------------
await click(`[...document.querySelectorAll(".sampler-options label")].find((l) => l.textContent === "Loop")`);
check("Loop shows its handles", await waitFor(async () => (await sound()).loop && (await app.evaluate(`!!${handle("loopStart")}`))));
await drag("loopStart", 1);
check("the loop starts where its handle is", await waitFor(async () => near((await sound()).loopStart, 1, 0.02)), JSON.stringify(await sound()));
await shot(app, "sampler-loop");
await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 60, start: 0, length: 8, velocity: 127 }] });
out = await exported("looped.wav");
check("a held note goes round past the sound's end", out.peak(3, 3.9) > 0.1, `${out.peak(3, 3.9)}`);

// ---- Its envelope and knobs ----------------------------------------------------------------------------
const setting = async (id) => (await state()).tracks[0].plugins[0].params.find((p) => p.id === id).value;
const pull = async (js, dx, dy) => {
  const b = await box(js), x = b.left + b.width / 2, y = b.top + b.height / 2;
  await mouse("mousePressed", x, y);
  for (const part of [0.5, 1]) await mouse("mouseMoved", x + dx * part, y + dy * part);
  await mouse("mouseReleased", x + dx, y + dy);
};
await pull(one('.effect-card .synth-handle[data-stage="sustain"] .synth-handle-dot'), 0, 27);
check("Sustain is dragged down on the envelope", await waitFor(async () => near(await setting("sustain"), 50, 5)), String(await setting("sustain")));
await app.send({ type: "edit.undo" });
check("…as one undo step", await waitFor(async () => (await setting("sustain")) === 100), String(await setting("sustain")));
await pull(one('.effect-card [data-param="attack"] .knob-dial'), 0, -40);
// A quarter of a turn on a range whose middle is 8% of 5 s: 5 * 0.25 ** (log 0.08 / log 0.5) = 0.032 s.
check("turning Attack up makes the sound start slower", await waitFor(async () => near(await setting("attack"), 0.032, 0.002)), String(await setting("attack")));
await app.send({ type: "edit.undo" });
check("its card shows everything without scrolling", await app.evaluate(`(() => { const b = ${one(".effect-card-body")}; return b.scrollHeight <= b.clientHeight && b.scrollWidth <= b.clientWidth; })()`));

// ---- Commands, and what can't be used ------------------------------------------------------------------
check("another root note", (await app.send({ type: "plugin.setSound", id, root: 72 })).ok && (await sound()).root === 72);
await app.send({ type: "plugin.setSound", id, start: 1.5, end: 1 });
check("times out of order are put in order", (await sound()).end === 0 || (await sound()).end > (await sound()).start, JSON.stringify(await sound()));
await app.send({ type: "edit.undo" });
fs.writeFileSync(path.join(scratch, "not.wav"), "no sound");
const bad = await app.send({ type: "plugin.loadSound", id, paths: [path.join(scratch, "not.wav")] });
check("a file that isn't audio changes nothing", !bad.ok && (await sound()).name === "My Tone", bad.error);
const several = await app.send({ type: "plugin.loadSound", id, paths: [file, file] });
check("more than one file is said", several.ok && several.warnings.length === 1, JSON.stringify(several));
await app.send({ type: "edit.undo" });

// ---- Saved and reopened --------------------------------------------------------------------------------
const before = await sound();
const song = path.join(scratch, "Sampled.label");
await app.send({ type: "project.saveAs", path: song });
fs.rmSync(file);
await app.send({ type: "project.new", discardChanges: true });
check("the song opens again", (await app.send({ type: "project.open", path: song })).ok);
const again = await sound();
check("with its sound as it was, kept in the song", !again.missing && again.name === "My Tone" && again.root === 72 && again.loop && again.start === before.start && again.loopStart === before.loopStart, JSON.stringify(again));

// ---- Its file gone, and back (daw/MissingFiles) ---------------------------------------------------------
const kept = path.join(song, "audio", fs.readdirSync(path.join(song, "audio")).find((f) => f.endsWith(".wav")));
const elsewhere = path.join(scratch, "elsewhere");
fs.mkdirSync(elsewhere);
await app.send({ type: "project.new", discardChanges: true });
fs.renameSync(kept, path.join(elsewhere, path.basename(kept)));
await app.send({ type: "project.open", path: song });
check("without its file it says so, and the status bar offers to find it", (await sound()).missing && (await waitFor(() => app.evaluate(`!!${one(".status-missing")}`))));
await app.send({ type: "clip.setNotes", id: (await state()).tracks[0].clips[0].id, notes: [{ pitch: 72, start: 0, length: 2, velocity: 127 }] });
out = await exported("silent.wav");
check("…and it's silent", out.peak(0, 1) === 0, `${out.peak(0, 1)}`);
const found = await app.send({ type: "project.findMissingFiles", folder: elsewhere });
check("found in a folder, it's there again", found.ok && found.found === 1 && (await waitFor(async () => !(await sound()).missing)) && (await waitFor(() => app.evaluate(`!${one(".status-missing")}`))), JSON.stringify(found));
out = await exported("found.wav");
check("…and plays, with nothing else changed", out.peak(0, 1) > 0.1, `${out.peak(0, 1)}`);

// Everything as it was found (as pads-test does).
for (let i = 0; i < 20 && (await app.evaluate(`!!${one("[aria-label='Up one folder']")}`)); i++) {
  await click(one("[aria-label='Up one folder']"));
  await sleep(100);
}
await app.send({ type: "browser.removeFolder", path: scratch });
if (!browserWas.open) await app.evaluate(`document.activeElement?.blur()`).then(() => key("b", "KeyB", 66));
await app.send({ type: "browser.setState", state: browserWas });
await app.evaluate(`document.activeElement?.blur()`);
if (await app.evaluate(`!!${one(".effects-panel")}`)) await key("d", "KeyD", 68);
await app.send({ type: "project.new", discardChanges: true });
app.close();
