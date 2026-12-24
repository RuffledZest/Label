import { fileURLToPath } from "node:url";
// Tempo changes along the song (Vocal Pro step 6): the tempo lane under the ruler (double-click
// to add, type the tempo; drag to move; keys to nudge and delete; the + at the playhead), the
// ruler, grid and transport readout following the map, a MIDI clip's notes on their beats in
// the piano roll and in an export, automation kept on its beat, save and reopen, undo.
// Usage: node tempo-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";
import { readWav } from "./audio-check.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
fs.mkdirSync(scratch, { recursive: true });
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const mouse = (type, x, y, buttons, modifiers = 0, clickCount = 1) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount, modifiers });
const click = async (x, y, count = 1) => {
  for (let i = 1; i <= count; i++) {
    await mouse("mousePressed", x, y, 1, 0, i);
    await mouse("mouseReleased", x, y, 0, 0, i);
  }
  await sleep(300);
};
async function drag(x1, y1, x2, y2) {
  await mouse("mousePressed", x1, y1, 1);
  for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 8, y1 + ((y2 - y1) * i) / 8, 1);
  await mouse("mouseReleased", x2, y2, 0);
  await sleep(400);
}
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(350);
};
const type = async (text) => {
  await app.call("Input.insertText", { text });
  await sleep(150);
};
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 100) {
    if (await fn()) return true;
    await sleep(100);
  }
  return false;
};
const tempos = (s) => s.tempos.map((t) => [Math.round(t.beat * 1000) / 1000, Math.round(t.bpm * 100) / 100]);
const flags = () => app.evaluate(`JSON.stringify([...document.querySelectorAll(".tempo-flag")].map((f) => { const r = f.getBoundingClientRect(); return { x: r.left, y: r.top + r.height / 2, text: f.textContent }; }))`).then(JSON.parse);
// Moves the playhead by Alt-clicking the ruler (off the grid), as a user would: a raw
// transport.seek doesn't move the UI's playhead. Needs pps (set once the clip is on screen).
let pps = 0;
const seek = async (time) => {
  const r = await rectOf(".ruler");
  const x = r.left + time * pps;
  await mouse("mousePressed", x, r.bottom - 6, 1, 1);
  await mouse("mouseReleased", x, r.bottom - 6, 0, 1);
  await sleep(400);
};
const readout = () => app.evaluate(`document.querySelector('.tempo input').value`);

// ---- A song: a bass note on every beat for four bars ---------------------------------
await app.send({ type: "project.new", discardChanges: true });
const bass = await app.send({ type: "track.add", kind: "instrument", preset: "bass" });
const clip = await app.send({ type: "clip.addMidi", trackId: bass.id, start: 0, length: 8 });
const beats = 16;
await app.send({
  type: "clip.setNotes",
  id: clip.id,
  notes: Array.from({ length: beats }, (_, i) => ({ pitch: 48, start: i, length: 0.2, velocity: 120 })),
});
let s = await state();
check("a new song has one tempo, shown as one flag", s.tempos.length === 1 && (await flags()).length === 1 && (await flags())[0].text === "120",
      JSON.stringify(await flags()));

// Pixels per second, from the clip (8 s at 120).
let clipBox = null;
await waitFor(async () => (clipBox = await rectOf(`[data-clip-id="${clip.id}"]`)) !== null);
pps = clipBox.width / 8;
const lane = await rectOf(".tempo-lane");
check("the tempo lane sits under the ruler", lane && lane.top >= (await rectOf(".arrange-ruler")).bottom - 1, JSON.stringify(lane));

// ---- Double-click the lane at bar 3, type 80 -----------------------------------------------
await click(lane.left + 4 * pps + 1, lane.top + lane.height / 2, 2);
const field = await waitFor(() => app.evaluate(`document.activeElement?.classList.contains("tempo-field")`));
check("double-clicking the lane opens a tempo field there", field);
await type("80");
await key("Enter", "Enter", 13);
s = await state();
check("Enter adds a tempo change at the snapped beat", JSON.stringify(tempos(s)) === JSON.stringify([[0, 120], [8, 80]]), JSON.stringify(tempos(s)));
check("…one undo step named for it", s.undoName === "Add Tempo Change", s.undoName);
check("…shown as a second flag", (await flags()).map((f) => f.text).join(",") === "120,80", JSON.stringify(await flags()));

// The clip keeps its beats: its notes after the change are later, the clip runs to beat 16.
const at80 = (beat) => 4 + (beat - 8) * 0.75; // seconds of a beat after the change
const c1 = s.tracks[0].clips[0];
check("the clip keeps its end on its beat (longer in seconds)", Math.abs(c1.start + c1.length - at80(16)) < 1e-3, `ends ${(c1.start + c1.length).toFixed(3)} s`);

// ---- The ruler, the grid and the transport follow the map ------------------------------------
const marks = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".ruler-mark")].map((m) => [m.textContent, m.getBoundingClientRect().left]))`).then(JSON.parse);
const ruler = await rectOf(".ruler");
const bar4 = marks.find(([t]) => t === "4");
check("the ruler's bar 4 is where beat 12 falls (7 s)", bar4 && Math.abs((bar4[1] - ruler.left) / pps - at80(12)) < 0.03, JSON.stringify(bar4));
const layers = await app.evaluate(`getComputedStyle(document.querySelector(".arrange-grid")).getPropertyValue("--grid-mask").split("repeating-linear-gradient").length - 1`);
check("the lanes' grid has bar and beat lines per tempo", layers === 4, `${layers} layers`);
await seek(5);
check("the transport shows the tempo at the playhead (80 after the change)", (await readout()) === "80", await readout());
check("…and bars.beats on the map (5 s = bar 3, beat 2)", (await app.evaluate(`document.querySelector('.position-bars').textContent`)).startsWith("3.2."));
await seek(1);
check("…120 before it", (await readout()) === "120", await readout());

// ---- MIDI on the beat: the piano roll and an export -------------------------------------------
await click(clipBox.left + 20, clipBox.top + 20, 2);
await waitFor(async () => (await rectOf(".piano-roll")) !== null);
await seek(at80(10));
await sleep(300);
const head = await rectOf(".pr-playhead");
const note10 = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".pr-note")].map((n) => n.getBoundingClientRect().left).sort((a, b) => a - b)[10])`).then(JSON.parse);
check("the piano roll's playhead at beat 10's time is on beat 10's note", head && Math.abs(head.left - note10) < 3, `playhead ${head?.left}, note ${note10}`);
await key("Escape", "Escape", 27);

const out = path.join(scratch, "tempo-change.wav");
fs.rmSync(out, { force: true });
const exported = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
check("the song exports", exported.ok, exported.error);
if (exported.ok) {
  // Onsets: where the sound starts after a quiet moment (5 ms frames; how loud a note's first frame
  // is varies, as the bass starts anywhere in its wave).
  const { samples, rate } = readWav(out);
  const frame = Math.round(rate * 0.005);
  const levels = [];
  for (let i = 0; i + frame <= samples.length; i += frame) {
    let sum = 0;
    for (let k = i; k < i + frame; k++) sum += samples[k] * samples[k];
    levels.push(Math.sqrt(sum / frame));
  }
  const loud = Math.max(...levels);
  const onsets = [];
  let quiet = 10;
  levels.forEach((l, i) => {
    if (l < loud * 0.05) quiet++;
    else {
      if (quiet >= 6) onsets.push((i * frame) / rate);
      quiet = 0;
    }
  });
  const expected = Array.from({ length: beats }, (_, b) => (b <= 8 ? b * 0.5 : at80(b)));
  const off = expected.map((t, i) => Math.abs((onsets[i] ?? 99) - t));
  check("every note starts on its beat in the export (within 10 ms)", onsets.length === beats && Math.max(...off) < 0.01,
        `${onsets.length} onsets, worst ${(Math.max(...off) * 1000).toFixed(1)} ms; ${onsets.map((t) => t.toFixed(3)).join(" ")}`);
}

// ---- Automation keeps its beat when the tempo before it changes ------------------------------
const volumeKey = s.tracks[0].automation.volume;
await app.send({ type: "automation.setPoints", key: volumeKey, points: [at80(12), 0.5, 0], action: "Point" });
await seek(5);
await app.evaluate(`(() => { const i = document.querySelector('.tempo input'); i.focus(); i.select(); })()`);
await type("60");
await key("Enter", "Enter", 13);
s = await state();
check("editing the readout changes the tempo at the playhead only", JSON.stringify(tempos(s)) === JSON.stringify([[0, 120], [8, 60]]), JSON.stringify(tempos(s)));
const point = s.tracks[0].automation.lanes.find((l) => l.key === volumeKey)?.points[0];
check("an automation point after the change stays on its beat (beat 12: 7 s -> 8 s)", Math.abs(point - 8) < 1e-3, `at ${point}`);

// ---- Drag the change from bar 3 to bar 4 --------------------------------------------------------
let f = (await flags())[1];
await drag(f.x + 2, f.y, f.x + 2 + 2 * pps, f.y); // beat 12 at the tempo before it: 6 s
s = await state();
check("dragging a flag moves the change, snapped to the grid", JSON.stringify(tempos(s)) === JSON.stringify([[0, 120], [12, 60]]), JSON.stringify(tempos(s)));
check("…one undo step", s.undoName === "Move Tempo Change", s.undoName);
f = (await flags())[0];
await drag(f.x + 6, f.y, f.x + 6 + pps, f.y);
check("the song's first tempo stays at the start", JSON.stringify(tempos(await state())) === JSON.stringify([[0, 120], [12, 60]]));

// ---- Keys on a flag ---------------------------------------------------------------------------
await app.evaluate(`document.querySelectorAll(".tempo-flag")[1].focus()`);
await key("ArrowUp", "ArrowUp", 38);
s = await state();
check("Up on a flag raises its tempo by 1", s.tempos[1]?.bpm === 61, JSON.stringify(tempos(s)));
await key("Delete", "Delete", 46);
s = await state();
check("Delete removes the change", s.tempos.length === 1, JSON.stringify(tempos(s)));
await app.send({ type: "edit.undo" });
s = await state();
check("undo brings it back", JSON.stringify(tempos(s)) === JSON.stringify([[0, 120], [12, 61]]), JSON.stringify(tempos(s)));

// ---- The + adds a change at the playhead ------------------------------------------------------
await seek(2);
const plus = await rectOf('[data-row="tempo"] .tempo-add');
await click(plus.left + plus.width / 2, plus.top + plus.height / 2);
s = await state();
check("+ adds a change at the playhead (beat 4), at the tempo playing there", JSON.stringify(tempos(s)) === JSON.stringify([[0, 120], [4, 120], [12, 61]]), JSON.stringify(tempos(s)));

// ---- A tempo that glides to the next, from its flag's menu --------------------------------------
const menuOn = async (index) => {
  const f = (await flags())[index];
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x: f.x + 12, y: f.y, button: "right", buttons: 2, clickCount: 1 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x: f.x + 12, y: f.y, button: "right", buttons: 0, clickCount: 1 });
  await sleep(300);
};
const item = (label) => app.evaluate(`(() => { const b = [...document.querySelectorAll('.menu-item')].find((x) => x.textContent.startsWith(${JSON.stringify(label)})); if (!b) return "none"; const was = b.disabled ? "off" : b.getAttribute("aria-checked"); if (!b.disabled) b.click(); return was; })()`);
await menuOn(2);
check("the last tempo has nothing to glide to", (await item("Glide to the Next Tempo")) === "off");
await key("Escape", "Escape", 27);
const jumpTime = (await state()).tempos[2].time; // 120 to beat 12: 6 s
await menuOn(1);
check("its menu makes a tempo glide to the next one", (await item("Glide to the Next Tempo")) === "false");
await sleep(500);
s = await state();
// 120 to 61 evenly over 8 beats: 8 * (60 / 59) * ln (120 / 61) = 5.50 s after beat 4 (2 s).
check("the song slows down evenly to it", s.tempos[1].ramp === true && Math.abs(jumpTime - 6) < 1e-3 && Math.abs(s.tempos[2].time - 7.5) < 0.1, `${s.tempos[2].time}`);
const wedge = await rectOf(".tempo-glide");
const ends = await flags();
check("a wedge joins the two flags", wedge && Math.abs(wedge.left - ends[1].x) < 1.5 && Math.abs(wedge.right - ends[2].x) < 1.5 && ends.length === 3, JSON.stringify({ wedge, ends }));
await seek(4.5);
const midway = Number(await readout());
check("the tempo box follows it at the playhead", midway > 62 && midway < 119 && midway !== 120, `${midway}`);
await shot(app, "tempo-glide");
await drag(ends[2].x + 1, ends[2].y, ends[2].x + 1 - 2 * pps, ends[2].y);
s = await state();
const dropped = await flags();
check("dragging the tempo it glides to: the flag stays where it was put", s.tempos[1].ramp && s.tempos[2].beat < 12 && Math.abs(dropped[2].x - (ends[2].x - 2 * pps)) < pps * 0.5, JSON.stringify([tempos(s), dropped[2], ends[2]]));
await app.send({ type: "edit.undo" });
const names = [(await state()).undoName];
await app.send({ type: "edit.undo" });
s = await state();
check("…each one undo step", names[0] === "Glide Between Tempos" && !s.tempos[1].ramp && Math.abs(s.tempos[2].time - 6) < 1e-3, `${names} ${JSON.stringify(tempos(s))}`);
await app.send({ type: "tempo.ramp", index: 1, ramp: true });
s = await state();

// ---- Save and reopen --------------------------------------------------------------------------
const bundle = path.join(scratch, "tempo-test.label");
fs.rmSync(bundle, { recursive: true, force: true });
const before = { tempos: tempos(s), clip: s.tracks[0].clips[0] };
check("saved", (await app.send({ type: "project.saveAs", path: bundle })).ok);
await app.send({ type: "project.new", discardChanges: true });
check("opened again", (await app.send({ type: "project.open", path: bundle })).ok);
s = await state();
check("the tempo map comes back as saved, gliding", s.tempos[1].ramp === true && JSON.stringify(tempos(s)) === JSON.stringify(before.tempos), JSON.stringify(tempos(s)));
const c2 = s.tracks[0].clips[0];
check("…and the clip with it", Math.abs(c2.start - before.clip.start) < 1e-6 && Math.abs(c2.length - before.clip.length) < 1e-3 && c2.notes.length === beats,
      `${c2.start} + ${c2.length} vs ${before.clip.start} + ${before.clip.length}`);

// ---- Clips keep their beats in another tempo --------------------------------------------------
// 120 for two bars (4 s), then 60: a bar lasts 2 s before beat 8 and 4 s after it.
await app.send({ type: "project.new", discardChanges: true });
const keys = await app.send({ type: "track.add", kind: "instrument" });
const bars = [];
for (const start of [0, 2]) bars.push((await app.send({ type: "clip.addMidi", trackId: keys.id, start, length: 2 })).id);
await app.send({ type: "clip.setNotes", id: bars[0], notes: [0, 1, 2, 3].map((start) => ({ pitch: 60 + start, start, length: 1, velocity: 100 })) });
await app.send({ type: "tempo.add", beat: 8, bpm: 60 });
const spans = async () =>
  (await state()).tracks[0].clips.map((c) => [c.start, c.start + c.length].map((x) => Math.round(x * 100) / 100)).sort((a, b) => a[0] - b[0]).map((c) => c.join("-")).join(" ");
check("two bars at 120, then 60", (await spans()) === "0-2 2-4", await spans());
await app.send({ type: "clip.move", moves: [{ id: bars[0], start: 4 }, { id: bars[1], start: 6 }], anchor: bars[0] });
check("clips dragged together into the slower part stay a bar long, one after the other", (await spans()) === "4-8 8-12", await spans());
const slow = (await state()).tracks[0].clips.find((c) => c.id === bars[0]);
check("…with every note", slow.notes.map((n) => `${n.start}+${n.length}`).join(" ") === "0+1 1+1 2+1 3+1", JSON.stringify(slow.notes));
await app.send({ type: "edit.undo" });
check("…one undo step", (await spans()) === "0-2 2-4", await spans());
await app.send({ type: "clip.copy", ids: bars });
await app.send({ type: "clip.paste", start: 4, exact: true });
check("pasted there, the same", (await spans()) === "0-2 2-4 4-8 8-12", await spans());
await app.send({ type: "edit.undo" });
await app.send({ type: "clip.duplicate", ids: bars });
check("duplicated into it, the same", (await spans()) === "0-2 2-4 4-8 8-12", await spans());
await app.send({ type: "edit.undo" });
await app.send({ type: "clip.move", id: bars[1], start: 4 });
await app.send({ type: "clip.move", id: bars[1], start: 2 });
check("there and back, as it was", (await spans()) === "0-2 2-4", await spans());
await app.send({ type: "project.new", discardChanges: true });
app.close();
