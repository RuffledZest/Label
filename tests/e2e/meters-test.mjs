import { fileURLToPath } from "node:url";
// Time-signature changes along the song (arranging step 2): the Signature lane under the tempo
// lane (double-click to add, type "3" or "3/4"; drag to another bar; keys to change, move and
// delete), the ruler and the piano roll counting bars on them, nothing moving in time, refusals,
// undo, a change to the song's own beat note, save and reopen.
// Usage: node meters-test.mjs   (expects the app already running with the DevTools port)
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
const mouse = (type, x, y, buttons, modifiers = 0, clickCount = 1) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount, modifiers });
const doubleClick = async (x, y) => {
  for (let i = 1; i <= 2; i++) {
    await mouse("mousePressed", x, y, 1, 0, i);
    await mouse("mouseReleased", x, y, 0, 0, i);
  }
  await sleep(350);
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
const meters = (s) => s.timeSignatures.map((m) => `${m.bar}:${m.numerator}/${m.denominator}`).join(" ");
const flags = () => app.evaluate(`JSON.stringify([...document.querySelectorAll(".meter-flag")].map((f) => { const r = f.getBoundingClientRect(); return { x: r.left, y: r.top + r.height / 2, text: f.textContent }; }))`).then(JSON.parse);
const rulerMark = (bar) => app.evaluate(`(() => { const m = [...document.querySelectorAll(".ruler-mark")].find((e) => e.textContent === "${bar}"); return m ? m.getBoundingClientRect().left : null; })()`);
const notices = () => app.evaluate(`document.querySelector('.notice')?.textContent ?? ""`);

// ---- A song with a MIDI clip; the note at beat 20 must stay where it plays ----------------
await app.send({ type: "project.new", discardChanges: true });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const clip = await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 16 });
await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 60, start: 20, length: 1, velocity: 100 }] });
let s = await state();
check("a new song has its own time signature, 4/4 at bar 1", meters(s) === "1:4/4", meters(s));
check("…shown as one flag in the Signature lane", (await flags()).length === 1 && (await flags())[0].text === "4/4", JSON.stringify(await flags()));

// Pixels per second, from the clip (16 s at 120 bpm).
let clipBox = null;
await waitFor(async () => (clipBox = await rectOf(`[data-clip-id="${clip.id}"]`)) !== null);
const pps = clipBox.width / 16;
const lane = await rectOf(".meter-lane");
const xAt = (seconds) => lane.left + seconds * pps;
const laneY = lane.top + lane.height / 2;

// ---- Add by double-click: 3/4 at bar 3 (8 beats = 4 s) ---------------------------------------
await doubleClick(xAt(4.0) + 3, laneY);
const field = await app.evaluate(`document.activeElement?.classList.contains("meter-field") ? document.activeElement.getAttribute("aria-label") : null`);
check("double-clicking the lane at bar 3 opens a field for a new signature there", typeof field === "string" && field.includes("bar 3"), field);
await key("a", "KeyA", 65, 2); // select all
await type("3");
await key("Enter", "Enter", 13);
await waitFor(async () => (await state()).timeSignatures.length === 2);
s = await state();
check("typing 3 adds 3/4 at bar 3", meters(s) === "1:4/4 3:3/4", meters(s));
// Bars from 3 on are 3/4 (1.5 s at 120 bpm): bar n starts at 4 + (n - 3) * 1.5 s. Zoomed out, the
// ruler labels every second or fourth bar, so check whichever of bars 4-7 it shows.
const shown = (await Promise.all([4, 5, 6, 7].map(async (n) => [n, await rulerMark(n)]))).filter(([, x]) => x !== null);
check("the ruler's bars after bar 3 are 3/4 bars (bar 4 at 5.5 s, bar 5 at 7 s, ...)",
  shown.length > 0 && shown.every(([n, x]) => Math.abs(x - xAt(4 + (n - 3) * 1.5)) < 3), JSON.stringify(shown));

// ---- Typed refusals --------------------------------------------------------------------------
await doubleClick(xAt(11.0) + 3, laneY); // bar 8 (8 + 5 * 3 = beat 23 = 11.5 s; 11 s is nearer bar 7.67 -> bar 8)
await key("a", "KeyA", 65, 2);
await type("3/8");
await key("Enter", "Enter", 13);
s = await state();
check("a change with another beat note (3/8 in a 4/4 song) is refused", meters(s) === "1:4/4 3:3/4", meters(s));
for (let i = 0; i < 60 && !/bottom number/.test(await notices()); i++) await sleep(50); // the notice comes after the reply
check("…saying why", /bottom number/.test(await notices()), await notices());
const atBar1 = await app.send({ type: "timeSignature.add", bar: 1, numerator: 3 });
check("a change at bar 1 is refused (bar 1 is the song's own)", !atBar1.ok, atBar1.error);

// ---- Drag to bar 4 ---------------------------------------------------------------------------
let f = await flags();
await drag(f[1].x + 6, f[1].y, xAt(5.5) + 6, f[1].y);
await waitFor(async () => (await state()).timeSignatures[1]?.bar === 4);
s = await state();
check("dragging the flag moves the change to bar 4", meters(s) === "1:4/4 4:3/4", meters(s));

// ---- Keys: Up adds a beat, Right moves a bar, Delete removes; undo brings it back --------------
await app.evaluate(`document.querySelectorAll(".meter-flag")[1].focus(); true`);
await key("ArrowUp", "ArrowUp", 38);
await waitFor(async () => (await state()).timeSignatures[1]?.numerator === 4);
s = await state();
check("Up gives its bars a beat more (4/4)", meters(s) === "1:4/4 4:4/4", meters(s));
await key("ArrowDown", "ArrowDown", 40);
await key("ArrowDown", "ArrowDown", 40);
await waitFor(async () => (await state()).timeSignatures[1]?.numerator === 2);
await key("ArrowRight", "ArrowRight", 39);
await waitFor(async () => (await state()).timeSignatures[1]?.bar === 5);
s = await state();
check("Down twice and Right: 2/4 at bar 5", meters(s) === "1:4/4 5:2/4", meters(s));
await key("Delete", "Delete", 46);
await waitFor(async () => (await state()).timeSignatures.length === 1);
check("Delete removes it", meters(await state()) === "1:4/4");
await key("z", "KeyZ", 90, 2);
await waitFor(async () => (await state()).timeSignatures.length === 2);
check("undo brings it back", meters(await state()) === "1:4/4 5:2/4", meters(await state()));

// ---- A second change keeps its bar when the first changes; nothing moves in time ----------------
await app.send({ type: "timeSignature.add", bar: 8, numerator: 5 });
await app.send({ type: "timeSignature.set", index: 1, numerator: 3 });
s = await state();
check("changing the first change keeps the second at its bar", meters(s) === "1:4/4 5:3/4 8:5/4", meters(s));
const clipNow = s.tracks.flatMap((t) => t.clips).find((c) => c.id === clip.id);
check("the MIDI clip and its note stay where they were (in seconds and beats)", clipNow.start === 0 && clipNow.length === 16 && clipNow.notes[0].start === 20,
  JSON.stringify({ start: clipNow.start, length: clipNow.length, note: clipNow.notes[0].start }));

// ---- The piano roll draws the song's bars: 4 beats to bar 5, 3 to bar 8, then 5 ------------------
clipBox = await rectOf(`[data-clip-id="${clip.id}"]`);
await doubleClick(clipBox.left + 20, clipBox.top + clipBox.height / 2);
await waitFor(async () => (await rectOf(".piano-roll")) !== null);
const prBars = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".pr-ruler span")].map((e) => ({ bar: +e.textContent, x: e.getBoundingClientRect().left })))`).then(JSON.parse);
const xOfBar = (n) => prBars.find((b) => b.bar === n)?.x;
const perBeat = (xOfBar(2) - xOfBar(1)) / 4;
const beatsBetween = (a, b) => Math.round(((xOfBar(b) - xOfBar(a)) / perBeat) * 100) / 100;
check("the piano roll numbers the song's bars", [1, 5, 8, 9].every((n) => xOfBar(n) !== undefined), prBars.map((b) => b.bar).join(" "));
check("…a 3/4 bar is three beats and a 5/4 bar five", beatsBetween(1, 5) === 16 && beatsBetween(5, 6) === 3 && beatsBetween(8, 9) === 5,
  `1-5: ${beatsBetween(1, 5)}, 5-6: ${beatsBetween(5, 6)}, 8-9: ${beatsBetween(8, 9)}`);
const lines = await app.evaluate(`document.querySelectorAll(".pr-bar-line").length`);
// The clip is 32 beats and the editor shows 16 more: 48 beats are bars 1-12 (bar 12 starts at beat 45).
check("…with a line in the grid for each bar", lines === 12, `${lines} lines`);
await shot(app, "piano-roll-meters");
await key("Escape", "Escape", 27);
await waitFor(async () => (await rectOf(".piano-roll")) === null);

// ---- The song's own beat note: 6/8 for the whole song --------------------------------------------
const sixEight = await app.send({ type: "timeSignature.set", index: 0, numerator: 6, denominator: 8 });
s = await state();
check("setting the song's own signature to 6/8 changes the beat note everywhere", sixEight.ok && s.timeSignature.join("/") === "6/8"
  && s.timeSignatures.every((m) => m.denominator === 8), meters(s));
check("…and the transport's signature menu shows it", (await app.evaluate(`[...document.querySelectorAll("button")].some((b) => b.textContent === "6/8")`)) === true);
await app.send({ type: "timeSignature.set", index: 0, numerator: 4, denominator: 4 });

// ---- Save and reopen -----------------------------------------------------------------------------
const bundle = path.join(scratch, "Meters.label");
fs.rmSync(bundle, { recursive: true, force: true });
const before = meters(await state());
check("saved", (await app.send({ type: "project.saveAs", path: bundle })).ok);
const json = JSON.parse(fs.readFileSync(path.join(bundle, "project.json"), "utf8"));
check("project.json is version 10 or later with the changes", json.version >= 10 && json.tempo.meters?.length === 2, JSON.stringify(json.tempo));
await app.send({ type: "project.new", discardChanges: true });
check("opened again", (await app.send({ type: "project.open", path: bundle })).ok);
await waitFor(async () => (await state()).timeSignatures.length === 3);
check("…with the same time signatures", meters(await state()) === before, `${meters(await state())} vs ${before}`);

await app.send({ type: "project.new", discardChanges: true });
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
