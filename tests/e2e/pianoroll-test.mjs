import { fileURLToPath } from "node:url";
// Piano roll: open by double-click, draw notes, move, resize, velocity, delete, undo, render.
// Usage: node pianoroll-test.mjs   (expects the app already running with the DevTools port)
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";

void fileURLToPath; void path;
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1, modifiers = 0) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount, modifiers });
const click = async (x, y, clickCount = 1) => { await mouse("mousePressed", x, y, 1, clickCount); await mouse("mouseReleased", x, y, 0, clickCount); await sleep(250); };
async function drag(x1, y1, x2, y2) {
  await mouse("mousePressed", x1, y1, 1);
  for (let i = 1; i <= 6; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 6, y1 + ((y2 - y1) * i) / 6, 1);
  await mouse("mouseReleased", x2, y2, 0);
  await sleep(350);
}
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(350);
};
const notesOf = (s) => s.tracks[0].clips[0].notes;

await app.send({ type: "project.new", discardChanges: true });
const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 8 });
// Double-click the clip: the piano roll opens (once the clip is on screen).
let clipBox = null;
for (let i = 0; i < 50 && !clipBox; i++) {
  await sleep(100);
  clipBox = await rect(`[data-clip-id="${c.id}"]`);
}
await click(clipBox.left + 40, clipBox.top + 40, 2);
await sleep(500);
check("double-clicking a MIDI clip opens the piano roll", (await rect(".piano-roll")) !== null);

// Geometry from the page: grid origin, beat width, row height 14.
const grid = await rect(".pr-grid");
const pxPerBeat = await app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.pr-grid')).getPropertyValue('--beat'))`);
const yOf = (pitch) => grid.top + (127 - pitch) * 14 + 7;
const xOf = (beat) => grid.left + beat * pxPerBeat;

// The grid is scrolled to middle C on open; draw C4 at beat 0 and E4 at beat 1 (default length 1 beat).
await click(xOf(0) + 2, yOf(60));
await click(xOf(1) + 2, yOf(64));
let s = await state();
check("clicking empty grid adds notes", notesOf(s).length === 2 && notesOf(s)[0].pitch === 60 && notesOf(s)[1].pitch === 64,
      JSON.stringify(notesOf(s).map((n) => [n.pitch, n.start, n.length])));

// Drag the E up two semitones to F#4 and right one beat.
await drag(xOf(1) + 10, yOf(64), xOf(2) + 10, yOf(66));
s = await state();
const moved = notesOf(s).find((n) => n.pitch === 66);
check("dragging a note moves it in time and pitch (snapped)", moved && moved.start === 2, JSON.stringify(moved));

// Resize the C from 1 beat to 2 beats by its right edge.
await drag(xOf(1) - 2, yOf(60), xOf(2) - 2, yOf(60));
s = await state();
const c4 = notesOf(s).find((n) => n.pitch === 60);
check("dragging a note's right edge resizes it", c4 && c4.length === 2, JSON.stringify(c4));

// Velocity lane: drag the C's bar down.
const bars = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-velocity-bar')].map(b => b.getBoundingClientRect()))`).then(JSON.parse);
const lane = await rect(".pr-velocity-track");
const c4Bar = bars.reduce((a, b) => (b.left < a.left ? b : a));
await drag(c4Bar.left + 2, c4Bar.top + 4, c4Bar.left + 2, lane.top + lane.height * 0.6);
s = await state();
const c4v = notesOf(s).find((n) => n.pitch === 60);
check("the velocity lane changes velocity", c4v && c4v.velocity < 70, `velocity=${c4v?.velocity}`);

// Select the F# and delete it with the Delete key; the clip itself must stay.
await click(xOf(2) + 10, yOf(66));
await key("Delete", "Delete", 46);
s = await state();
check("Delete removes the selected note, not the clip", s.tracks[0].clips.length === 1 && notesOf(s).length === 1, `${notesOf(s).length} notes`);

// Undo brings it back.
await key("z", "KeyZ", 90, 2);
s = await state();
check("Ctrl+Z undoes the note edit", notesOf(s).length === 2);

// Space plays the song with the piano roll open: its notes sound through the instrument.
await app.send({ type: "clip.setNotes", id: c.id, notes: [...notesOf(s), { pitch: 60, start: 0, length: 4, velocity: 110 }] });
await app.send({ type: "transport.seek", time: 0 });
await app.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
await key(" ", "Space", 32);
await sleep(1200);
await key(" ", "Space", 32);
const heard = await app.evaluate(`window.__ticks.filter(t => t.playing).map(t => Math.max(...(t.levels?.[${JSON.stringify(t.id)}] ?? [-100])))`);
check("Space with the piano roll open plays its notes", heard.length > 5 && Math.max(...heard) > -40 && (await rect(".piano-roll")) !== null,
  `${heard.length} ticks, peak ${Math.max(-100, ...heard).toFixed(1)} dB` +
  (Math.max(...heard) > -40 ? "" : `; last tick ${await app.evaluate(`window.__ticks.filter(t => t.playing).slice(-1).map(t => JSON.stringify({ position: t.position, master: t.peakDb, levels: t.levels }))[0] ?? "no playing tick"`)}`));
await key("z", "KeyZ", 90, 2);
s = await state();

// Ctrl+scroll zooms about the pointer: the beat under it stays under it, scrolled or not.
const gridBox = await rect(".pr-grid");
const scrollerBox = JSON.parse(await app.evaluate(`JSON.stringify(document.querySelector(".piano-roll-canvas").parentElement.getBoundingClientRect())`));
const pointer = { x: scrollerBox.left + 400, y: scrollerBox.top + scrollerBox.height / 2 };
const view = async () => JSON.parse(await app.evaluate(`(() => {
  const grid = document.querySelector(".pr-grid"), px = parseFloat(grid.style.getPropertyValue("--beat"));
  return JSON.stringify({ px, beat: (${pointer.x} - grid.getBoundingClientRect().left) / px });
})()`));
const wheel = async (deltaY) => {
  await app.call("Input.dispatchMouseEvent", { type: "mouseWheel", ...pointer, deltaX: 0, deltaY, modifiers: 2 });
  await sleep(300);
};
// Every frame drawn meanwhile: how far the velocity bars are from under the grid.
await app.evaluate(`(() => {
  const gap = () => document.querySelector(".pr-velocity-inner").getBoundingClientRect().left - document.querySelector(".pr-grid").getBoundingClientRect().left;
  const drawn = new MessageChannel(), seen = (window.__laneGaps = [gap()]);
  drawn.port1.onmessage = () => document.querySelector(".pr-velocity-inner") && seen.push(gap());
  const next = () => { if (!window.__laneGaps) return; drawn.port2.postMessage(0); requestAnimationFrame(next); };
  requestAnimationFrame(next);
})()`);
const zoomViews = [await view()];
for (const by of [-300, -300, 200]) {
  await wheel(by);
  zoomViews.push(await view());
}
check("Ctrl+scroll in the piano roll zooms about the pointer", gridBox !== null && zoomViews[2].px > zoomViews[0].px * 1.5 && zoomViews.every((v) => Math.abs(v.beat - zoomViews[0].beat) < 0.05),
  zoomViews.map((v) => `${v.px.toFixed(0)} px: ${v.beat.toFixed(3)}`).join(", "));

const gaps = JSON.parse(await app.evaluate(`(() => { const g = window.__laneGaps; window.__laneGaps = null; return JSON.stringify(g); })()`));
const furthest = Math.max(...gaps.map((g) => Math.abs(g - gaps[0])));
check("the velocity bars stay under their notes in every frame of a zoom", gaps.length > 20 && furthest < 1.5, `${gaps.length} frames, at most ${furthest.toFixed(1)} px off`);

// Escape closes (first clears selection, then closes).
await key("Escape", "Escape", 27);
await key("Escape", "Escape", 27);
check("Escape closes the piano roll", (await rect(".piano-roll")) === null);

// ---- The song's key, and other clips' notes ----------------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
const bass = await app.send({ type: "track.add", kind: "instrument", preset: "bass" });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const low = await app.send({ type: "clip.addMidi", trackId: bass.id, start: 0, length: 8 });
await app.send({ type: "clip.setNotes", id: low.id, notes: [{ pitch: 57, start: 0, length: 2, velocity: 100 }, { pitch: 62, start: 4, length: 2, velocity: 100 }] });
const part = await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 8 });
await app.send({ type: "clip.setNotes", id: part.id, notes: [{ pitch: 60, start: 1, length: 1, velocity: 100 }, { pitch: 64, start: 1, length: 1, velocity: 100 }, { pitch: 67, start: 1, length: 1, velocity: 100 }] });
const pitches = async () => (await state()).tracks[1].clips[0].notes.map((n) => n.pitch).join();
let partBox = null;
for (let i = 0; i < 50 && !partBox; i++) {
  await sleep(100);
  partBox = await rect(`[data-clip-id="${part.id}"]`);
}
await click(partBox.left + 60, partBox.top + 40, 2);
await sleep(400);
const button = (text) => app.evaluate(`JSON.stringify([...document.querySelectorAll(".piano-roll-bar button")].find((b) => b.textContent.trim() === ${JSON.stringify(text)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const press = async (text) => {
  const b = await button(text);
  if (!b) throw new Error(`Nothing named ${text}`);
  await click(b.left + b.width / 2, b.top + b.height / 2);
};
const choose = async (label, value) => {
  await app.evaluate(`(() => { const s = document.querySelector('.piano-roll-bar select[aria-label="${label}"]'); Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, "value").set.call(s, ${JSON.stringify(value)}); s.dispatchEvent(new Event("change", { bubbles: true })); })()`);
  await sleep(300);
};
await choose("Scale", "Minor");
s = await state();
check("the scale chosen in the bar is the song's", s.key?.scale === "Minor" && s.key.root === 0, JSON.stringify(s.key));
await choose("Key", "9");
s = await state();
check("...and so is its root", s.key?.root === 9, JSON.stringify(s.key));
check("rows outside it are dark, the root's are tinted", await app.evaluate(`document.querySelectorAll(".pr-black-row").length === 128 - Array.from({ length: 128 }, (_, p) => p).filter((p) => [0, 2, 3, 5, 7, 8, 10].includes((p + 3) % 12)).length && document.querySelectorAll(".pr-root-row").length === 10`),
  await app.evaluate(`document.querySelectorAll(".pr-black-row").length + " " + document.querySelectorAll(".pr-root-row").length`));
await press("Keep in key");
await key("a", "KeyA", 65, 2);
await key("ArrowUp", "ArrowUp", 38);
check("an arrow key moves a chord along the key", (await pitches()) === "62,65,69", await pitches());
await app.send({ type: "edit.undo" });
await sleep(200);
const g2 = await rect(".pr-grid");
const px2 = await app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.pr-grid')).getPropertyValue('--beat'))`);
await key("Escape", "Escape", 27);
await click(g2.left + 3 * px2 + 2, g2.top + (127 - 61) * 14 + 7);
check("a note put on a row outside it goes to the nearest one in it", (await pitches()) === "60,64,67,60", await pitches());
await app.send({ type: "edit.undo" });
await press("Other notes");
const ghostly = await app.evaluate(`document.querySelector(".pr-ghosts path")?.getAttribute("d") ?? ""`);
check("the bass's notes show behind, where they play", ghostly.split("M").length === 3 && ghostly.startsWith(`M0.0 ${(127 - 57) * 14 + 1}h`), ghostly);
await shot(app, "piano-key");
// As they were: both are kept while Label runs.
await press("Other notes");
await press("Keep in key");
// ---- Ctrl-drag selects what its box covers; Shift-drag adds ---------------------------------------------
{
  const at = (beat, pitch) => [g2.left + beat * px2, g2.top + (127 - pitch) * 14 + 7];
  const box = async ([x1, y1], [x2, y2], modifiers) => {
    await mouse("mousePressed", x1, y1, 1, 1, modifiers);
    for (let i = 1; i <= 6; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 6, y1 + ((y2 - y1) * i) / 6, 1, 1, modifiers);
    await mouse("mouseReleased", x2, y2, 0, 1, modifiers);
    await sleep(250);
  };
  const chosen = () => app.evaluate(`document.querySelectorAll('.pr-note[data-selected="true"]').length`);
  await box(at(0.5, 68), at(2.5, 59), 2);
  check("Ctrl-drag selects the notes in the box", (await chosen()) === 3, `${await chosen()}`);
  await drag(...at(1.5, 60), ...at(1.5, 62));
  check("they move together and stay selected", (await pitches()) === "62,66,69" && (await chosen()) === 3, await pitches());
  await box(at(0.5, 70), at(2.5, 68), 2);
  check("Ctrl-drag over one of them selects only that one", (await chosen()) === 1, `${await chosen()}`);
  await drag(...at(1.5, 69), ...at(1.5, 71));
  check("so it moves alone", (await pitches()) === "62,66,71", await pitches());
  await box(at(0.5, 63), at(2.5, 61), 8);
  check("Shift-drag adds to the selection", (await chosen()) === 2, `${await chosen()}`);
  await box(at(3, 65), at(3, 65), 2);
  check("Ctrl-click beside the notes selects none", (await chosen()) === 0, `${await chosen()}`);
}
// ---- Ctrl+Shift+scroll: taller rows ------------------------------------------------------------
{
  const rowOf = () => app.evaluate(`parseFloat(getComputedStyle(document.querySelector(".pr-key")).height)`);
  const g = JSON.parse(await app.evaluate(`JSON.stringify(document.querySelector(".piano-roll-scroll").getBoundingClientRect())`));
  const under = () => app.evaluate(`document.elementFromPoint(${g.x + 10}, ${g.y + 100}).closest(".pr-key")?.ariaLabel`);
  const wheel = async (deltaY) => {
    await app.call("Input.dispatchMouseEvent", { type: "mouseWheel", x: g.x + 10, y: g.y + 100, deltaX: 0, deltaY, modifiers: 10 });
    await sleep(300);
  };
  const before = await rowOf(), key = await under();
  await wheel(-300);
  check("Ctrl+Shift+scroll makes the rows taller", (await rowOf()) > before + 3, `${before} -> ${await rowOf()}`);
  check("...around the row under the pointer", (await under()) === key, `${key}, ${await under()}`);
  await wheel(300);
  check("...and back", (await rowOf()) === before, `${await rowOf()}`);
}

await key("Escape", "Escape", 27);
await app.send({ type: "project.new", discardChanges: true });

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
