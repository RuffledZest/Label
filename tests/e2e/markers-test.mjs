import { fileURLToPath } from "node:url";
// Song markers (arranging step 3): the Markers lane under the ruler (double-click to add and name
// one; click to go there; drag to move; Enter to rename or pick a colour; Delete), M to add one at
// the playhead, , and . to jump between them, refusals, undo, markers keeping their bars when the
// tempo changes, the AI's set_marker, save and reopen.
// Usage: node markers-test.mjs   (expects the app already running with the DevTools port)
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
const click = async (x, y) => {
  await mouse("mousePressed", x, y, 1);
  await mouse("mouseReleased", x, y, 0);
  await sleep(350);
};
const doubleClick = async (x, y) => {
  for (let i = 1; i <= 2; i++) {
    await mouse("mousePressed", x, y, 1, 0, i);
    await mouse("mouseReleased", x, y, 0, 0, i);
  }
  await sleep(400);
};
async function drag(x1, y1, x2, y2) {
  await mouse("mousePressed", x1, y1, 1);
  for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 8, y1 + ((y2 - y1) * i) / 8, 1);
  await mouse("mouseReleased", x2, y2, 0);
  await sleep(400);
}
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers, text: k.length === 1 && !modifiers ? k : undefined });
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
const listed = (s) => s.markers.map((m) => `${m.name}@${Math.round(m.beat * 1000) / 1000}${m.colour ? ":" + m.colour : ""}`).join(" ");
const flags = () =>
  app.evaluate(`JSON.stringify([...document.querySelectorAll(".marker-flag")].map((f) => { const r = f.getBoundingClientRect(); return { x: r.left, y: r.top + r.height / 2, text: f.textContent, id: f.dataset.markerId }; }))`).then(JSON.parse);
const focused = () => app.evaluate(`document.activeElement?.className ?? ""`);
const bars = () => app.evaluate(`document.querySelector('.position-bars')?.textContent ?? ""`);
const notices = () => app.evaluate(`document.querySelector('.notice')?.textContent ?? ""`);
const blur = () => app.evaluate(`document.activeElement?.blur(); true`);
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

// ---- A song with a 16-second MIDI clip (120 bpm: a bar is 2 s) to measure the zoom by -------
await app.send({ type: "project.new", discardChanges: true });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const clip = await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 16 });
let s = await state();
check("a new song has no markers", Array.isArray(s.markers) && s.markers.length === 0 && (await flags()).length === 0, JSON.stringify(s.markers));

let clipBox = null;
await waitFor(async () => (clipBox = await rectOf(`[data-clip-id="${clip.id}"]`)) !== null);
pps = clipBox.width / 16;
const lane = await rectOf(".marker-lane");
check("the Markers lane sits above the tempo lane", lane && lane.bottom <= (await rectOf(".tempo-lane")).top + 1, JSON.stringify(lane));
const xAt = (seconds) => lane.left + seconds * pps;
const laneY = lane.top + lane.height / 2;

// ---- Double-click adds one on the grid and opens its name field ------------------------------
await doubleClick(xAt(4.0) + 1, laneY);
await waitFor(async () => (await state()).markers.length === 1);
s = await state();
check("double-clicking the lane at bar 3 adds a marker there, snapped to the grid", s.markers.length === 1 && Math.abs(s.markers[0].beat - 8) < 0.26, listed(s));
check("…named Marker 1", s.markers[0]?.name === "Marker 1", listed(s));
check("…with its name field open", (await focused()).includes("marker-field"), await focused());
await key("a", "KeyA", 65, 2);
await type("Verse");
await key("Enter", "Enter", 13);
await waitFor(async () => (await state()).markers[0]?.name === "Verse");
check("typing a name and Enter renames it", (await state()).markers[0]?.name === "Verse", listed(await state()));
check("…and the keyboard is back on its flag", (await focused()).includes("marker-flag"), await focused());
// Exactly on bar 3 from here on.
await app.send({ type: "marker.move", id: (await state()).markers[0].id, beat: 8 });

// ---- Enter reopens it; a colour applies at once ---------------------------------------------
await key("Enter", "Enter", 13);
check("Enter on a flag opens its editor", (await focused()).includes("marker-field"), await focused());
const swatch = await rectOf('.marker-swatch[data-colour="red"]');
check("…with the colours under the name", swatch !== null);
await shot(app, "1-editor");
await click(swatch.left + swatch.width / 2, swatch.top + swatch.height / 2);
await waitFor(async () => (await state()).markers[0]?.colour === "red");
check("clicking red colours it red", (await state()).markers[0]?.colour === "red", listed(await state()));
check("…and the name field stays open", (await focused()).includes("marker-field"), await focused());
check("…the flag drawn in red", (await app.evaluate(`document.querySelector(".marker-flag")?.dataset.colour`)) === "red");
await key("Escape", "Escape", 27);
check("Escape closes it", !(await focused()).includes("marker-field"), await focused());

// ---- M adds one at the playhead ----------------------------------------------------------------
await seek(8.0);
await blur();
await sleep(200);
await key("m", "KeyM", 77);
await waitFor(async () => (await state()).markers.length === 2);
check("M adds a marker at the playhead (bar 5, beat 16)", Math.abs(((await state()).markers[1]?.beat ?? -1) - 16) < 1e-6, listed(await state()));
check("…with its name field open", (await focused()).includes("marker-field"), await focused());
await type("Chorus");
await key("Enter", "Enter", 13);
await waitFor(async () => (await state()).markers[1]?.name === "Chorus");
s = await state();
check("named Chorus", listed(s) === "Verse@8:red Chorus@16", listed(s));
await shot(app, "2-two-markers");

// ---- Refusals: nothing changes -------------------------------------------------------------------
const twice = await app.send({ type: "marker.add", beat: 16, name: "Again" });
check("a second marker on the same beat is refused", !twice.ok && /already/.test(twice.error), twice.error);
const blank = await app.send({ type: "marker.set", id: s.markers[0].id, name: "  " });
check("an empty name is refused", !blank.ok, blank.error);
const colour = await app.send({ type: "marker.set", id: s.markers[0].id, name: "Half", colour: "beige" });
check("an unknown colour is refused, and the name in the same command isn't applied", !colour.ok && (await state()).markers[0].name === "Verse", colour.error);

// ---- , and . jump between them -------------------------------------------------------------------
await seek(0);
await blur();
await sleep(300);
await key(".", "Period", 190);
await waitFor(async () => (await bars()).startsWith("3.1."));
check(". goes to the next marker (Verse, bar 3)", (await bars()).startsWith("3.1."), await bars());
await key(".", "Period", 190);
await waitFor(async () => (await bars()).startsWith("5.1."));
check("…and again to Chorus (bar 5)", (await bars()).startsWith("5.1."), await bars());
await key(".", "Period", 190);
check("…and past the last one it stays", (await bars()).startsWith("5.1."), await bars());
await key(",", "Comma", 188);
await waitFor(async () => (await bars()).startsWith("3.1."));
check(", goes back to Verse", (await bars()).startsWith("3.1."), await bars());

// ---- Click goes there; drag moves --------------------------------------------------------------------
let f = await flags();
await click(f[1].x + 8, f[1].y);
await waitFor(async () => (await bars()).startsWith("5.1."));
check("clicking a marker moves the playhead to it", (await bars()).startsWith("5.1."), await bars());
f = await flags();
await drag(f[1].x + 8, f[1].y, xAt(12.0) + 8, f[1].y);
await waitFor(async () => Math.abs(((await state()).markers[1]?.beat ?? 0) - 24) < 1e-6);
check("dragging Chorus to 12 s moves it to bar 7 (beat 24)", Math.abs(((await state()).markers[1]?.beat ?? 0) - 24) < 1e-6, listed(await state()));

// ---- Keys on a flag: Right moves a grid step, Delete removes; undo brings it back -------------------
await app.evaluate(`document.querySelectorAll(".marker-flag")[1].focus(); true`);
const beforeRight = (await state()).markers[1].beat;
await key("ArrowRight", "ArrowRight", 39);
await waitFor(async () => (await state()).markers[1]?.beat > beforeRight);
check("Right moves it a grid step later", (await state()).markers[1]?.beat > beforeRight, listed(await state()));
await key("Delete", "Delete", 46);
await waitFor(async () => (await state()).markers.length === 1);
check("Delete removes it", (await state()).markers.length === 1, listed(await state()));
await key("z", "KeyZ", 90, 2);
await waitFor(async () => (await state()).markers.length === 2);
check("undo brings it back", (await state()).markers.length === 2 && (await state()).undoName !== "Delete Marker", listed(await state()));
await app.send({ type: "marker.move", id: (await state()).markers[1].id, beat: 24 });

// ---- A tempo change: markers keep their beats (and bars), and their flags follow -------------------
await app.send({ type: "tempo.set", index: 0, bpm: 60 });
s = await state();
check("at 60 bpm the markers keep their beats", listed(s) === "Verse@8:red Chorus@24", listed(s));
check("…and fall twice as late (Chorus at 24 s)", Math.abs(s.markers[1].time - 24) < 1e-6, String(s.markers[1].time));
await sleep(400);
const pps60 = (await rectOf(`[data-clip-id="${clip.id}"]`)).width / 32; // the clip keeps its beats: 32 s now
f = await flags();
check("…and their flags follow", Math.abs(f[1].x - (lane.left + 24 * pps60)) < 3, JSON.stringify({ x: f[1].x, want: lane.left + 24 * pps60 }));
await app.send({ type: "tempo.set", index: 0, bpm: 120 });

// ---- The AI: set_marker renames the one at a bar, or adds one ------------------------------------
check("an AI turn opens", (await app.send({ type: "ai.beginTurn", turn: "mark the sections" })).ok);
const named = (await app.send({ type: "ai.call", name: "set_marker", args: { name: "Hook", at_bar: 7 } })).result;
const added = (await app.send({ type: "ai.call", name: "set_marker", args: { name: "Outro", at_bar: 9 } })).result;
await app.send({ type: "ai.endTurn" });
s = await state();
check("the AI's set_marker renames bar 7's marker and adds one at bar 9", named?.ok && added?.ok && listed(s) === "Verse@8:red Hook@24 Outro@32",
  `${listed(s)} ${JSON.stringify(named)} ${JSON.stringify(added)}`);

// ---- Save and reopen ------------------------------------------------------------------------------
const bundle = path.join(scratch, "Markers.label");
fs.rmSync(bundle, { recursive: true, force: true });
const before = listed(await state());
check("saved", (await app.send({ type: "project.saveAs", path: bundle })).ok);
const json = JSON.parse(fs.readFileSync(path.join(bundle, "project.json"), "utf8"));
check("project.json has the markers", json.markers?.length === s.markers.length && json.markers[0].colour === "red", JSON.stringify(json.markers));
await app.send({ type: "project.new", discardChanges: true });
check("opened again", (await app.send({ type: "project.open", path: bundle })).ok);
await waitFor(async () => (await state()).markers.length === s.markers.length);
check("…with the same markers", listed(await state()) === before, `${listed(await state())} vs ${before}`);
await waitFor(async () => (await flags()).length === s.markers.length);
check("…drawn on the lane", (await flags()).map((x) => x.text).join(",") === s.markers.map((m) => m.name).join(","), JSON.stringify(await flags()));

const stray = await notices();
check("no error notices along the way", !/couldn't|error/i.test(stray), stray);

await app.send({ type: "project.new", discardChanges: true });
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
