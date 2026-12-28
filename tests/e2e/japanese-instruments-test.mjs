// The Japanese instruments: their group in the browser, the flute's Breath down to nothing and back on
// its card, undo, the strings' own knobs, the taiko kit, the export and reopening.
// Usage: node japanese-instruments-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "japanese");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, clickCount = 1) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount });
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
fs.rmSync(scratch, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });


const add = async (preset) => (await app.send({ type: "track.add", kind: "instrument", preset })).id;
const flute = await add("shakuhachi");
const pluginOf = async (id) => (await state()).tracks.find((t) => t.id === id).plugins[0];
const breath = async () => (await pluginOf(flute)).params.find((p) => p.id === "breath").value;
check("the track and its instrument say what it is", (await pluginOf(flute)).name === "Shakuhachi" && (await state()).tracks[0].name === "Shakuhachi");
const clip = await app.send({ type: "clip.addMidi", trackId: flute, start: 0, length: 2 });
await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 69, start: 0, length: 4, velocity: 100 }] });

await waitFor(() => app.evaluate(`!!${one(".track-header .track-name")}`));
await click(one(".track-header .track-name"));
await key("d", "KeyD", 68);
const knob = (id) => `${one(`[data-effect-type] [data-param="${id}"] .knob-dial`)}`;
check("its card has Breath, Vibrato, Room and Level", await waitFor(async () => (await Promise.all(["breath", "vibrato", "room", "level"].map((id) => app.evaluate(`!!${knob(id)}`)))).every(Boolean)));
await sleep(300); // the panel slides in
await shot(app, "shakuhachi-card");

/** The exported song: how loud it is above 6 kHz, where only breath is, and overall. */
const heard = async (name) => {
  const out = path.join(scratch, name);
  const r = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
  if (!r.ok) throw new Error(JSON.stringify(r));
  await waitFor(() => fs.existsSync(out) && fs.statSync(out).size > 1000, 20000);
  await sleep(300);
  const b = fs.readFileSync(out), at = b.indexOf("data") + 8, frames = Math.floor((b.length - at) / 6), x = [];
  for (let i = 0; i < Math.min(frames, 72000); i++) x.push(b.readIntLE(at + i * 6, 3) / 8388608);
  let high = 0, n = 0;
  for (let hz = 6000; hz <= 7000; hz += 50, n++) {
    let re = 0, im = 0;
    for (let i = 24000; i < 72000; i++) {
      const w = 0.5 - 0.5 * Math.cos((2 * Math.PI * (i - 24000)) / 48000);
      re += w * x[i] * Math.cos((2 * Math.PI * hz * i) / 48000);
      im += w * x[i] * Math.sin((2 * Math.PI * hz * i) / 48000);
    }
    high += (re * re + im * im) / 48000 ** 2;
  }
  return { breath: 10 * Math.log10(high / n + 1e-20), peak: x.reduce((a, v) => Math.max(a, Math.abs(v)), 0) };
};
const drag = async (js, by) => {
  const b = await box(js), x = b.left + b.width / 2, y = b.top + b.height / 2;
  await mouse("mousePressed", x, y);
  for (let i = 1; i <= 10; i++) await mouse("mouseMoved", x, y - (by * i) / 10);
  await mouse("mouseReleased", x, y - by);
  await sleep(200);
};

const normal = await heard("normal.wav");
check("it plays", normal.peak > 0.05 && normal.peak < 1, JSON.stringify(normal));
await drag(knob("breath"), -400);
check("Breath turns all the way down to 0", (await breath()) === 0, String(await breath()));
await shot(app, "shakuhachi-no-breath");
const none = await heard("none.wav");
check("...and then there is no air in the sound, only the tone", none.breath < normal.breath - 15 && none.peak > normal.peak * 0.7, `${none.breath.toFixed(1)} dB, was ${normal.breath.toFixed(1)}`);
await app.send({ type: "edit.undo" });
check("Undo brings it back", await waitFor(async () => Math.abs((await breath()) - 0.5) < 1e-6), String(await breath()));
await drag(knob("breath"), 400);
const airy = await heard("airy.wav");
check("all the way up it is airier", (await breath()) === 1 && airy.breath > normal.breath + 6, `${airy.breath.toFixed(1)} dB`);

// ---- The strings and the drums ---------------------------------------------------------------------
for (const [preset, name] of [["koto", "Koto"], ["shamisen", "Shamisen"], ["biwa", "Biwa"], ["shinobue", "Shinobue"]]) check(`${name} is added by name`, (await pluginOf(await add(preset))).name === name);
const biwa = (await state()).tracks.find((t) => t.name === "Biwa");
check("the strings have Buzz and Ring", ["buzz", "ring", "room", "level"].every((id) => biwa.plugins[0].params.some((p) => p.id === id)));
const taiko = await pluginOf(await add("kit-taiko"));
check("Taiko is a drum kit", taiko.type === "labelDrums" && taiko.kit.id === "taiko" && taiko.kit.all.some((k) => k.name === "Taiko"));

// ---- Saved -----------------------------------------------------------------------------------------
const song = path.join(scratch, "Japanese.label");
await app.send({ type: "project.saveAs", path: song });
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.open", path: song, discardChanges: true });
check("reopened, all are as they were", await waitFor(async () => {
  const s = await state();
  return s.tracks.map((t) => t.plugins[0]?.name).join() === "Shakuhachi,Koto,Shamisen,Biwa,Shinobue,Drums" && s.tracks[0].plugins[0].params.find((p) => p.id === "breath").value === 1;
}), (await state()).tracks.map((t) => t.plugins[0]?.name).join());

// ---- In the browser --------------------------------------------------------------------------------
const wasOpen = (await app.send({ type: "browser.get" })).state;
if (!wasOpen.open) await app.evaluate(`document.activeElement?.blur()`).then(() => key("b", "KeyB", 66));
await waitFor(() => app.evaluate(`!!${one(".browser")}`));
await app.evaluate(`[...document.querySelectorAll('.browser [role="tab"], .browser button')].find((b) => b.textContent.trim() === "Instruments")?.click()`);
await click(one('.browser input[type="search"], .browser input'));
await app.call("Input.insertText", { text: "japanese" });
const names = () => app.evaluate(`[...document.querySelectorAll(".browser-row .browser-name")].map((n) => n.textContent).join()`);
check("searching the browser for japanese finds all six", await waitFor(async () => (await names()) === "Koto,Shamisen,Biwa,Shakuhachi,Shinobue,Taiko"), await names());
await sleep(200);
await shot(app, "japanese-in-browser");
for (let i = 0; i < 8; i++) await key("Backspace", "Backspace", 8);
if (!wasOpen.open) await app.evaluate(`document.activeElement?.blur()`).then(() => key("b", "KeyB", 66));

await app.send({ type: "project.new", discardChanges: true });
app.close();
