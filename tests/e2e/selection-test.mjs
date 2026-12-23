import { fileURLToPath } from "node:url";
// Selecting several clips (Ctrl/Shift-click, drag a box), group move/copy/paste/delete, repeated
// paste, held keys, magnetic clip edges; piano roll quantize and lengthening a MIDI clip.
// Usage: node selection-test.mjs   (expects the app already running with the DevTools port)
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const mouse = (type, x, y, buttons, modifiers = 0, clickCount = 1) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount, modifiers });
const click = async (x, y, modifiers = 0, clickCount = 1) => {
  await mouse("mousePressed", x, y, 1, modifiers, clickCount);
  await mouse("mouseReleased", x, y, 0, modifiers, clickCount);
  await sleep(250);
};
async function drag(x1, y1, x2, y2, modifiers = 0) {
  await mouse("mousePressed", x1, y1, 1, modifiers);
  for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 8, y1 + ((y2 - y1) * i) / 8, 1, modifiers);
  await mouse("mouseReleased", x2, y2, 0, modifiers);
  await sleep(400);
}
const key = async (k, code, vk, modifiers = 0, autoRepeat = false) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers, autoRepeat });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(350);
};
const CTRL = 2;
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const starts = (s, i) => s.tracks[i].clips.map((c) => Math.round(c.start * 1000) / 1000).sort((a, b) => a - b);
const selectedCount = () => app.evaluate(`document.querySelectorAll('.clip[data-selected="true"]').length`);
const clipAt = (s, track, start) => s.tracks[track].clips.find((c) => Math.abs(c.start - start) < 1e-3);
const clipRect = (id) => rectOf(`[data-clip-id="${id}"]`);

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Drums.wav")], start: 0 });
let s = await state();
const trackId = s.tracks[0].id;
const a = s.tracks[0].clips[0];
await app.send({ type: "clip.copy", id: a.id });
await app.send({ type: "clip.paste", trackId, start: 16 });
await sleep(300);
// Playhead to 0 through the UI (its playhead estimate follows its own seeks, not raw commands).
const ruler0 = await rectOf(".ruler");
await click(ruler0.left + 1, ruler0.top + ruler0.height / 2);
// Zoom out (Ctrl + wheel) until 30 seconds fit, so every drag below stays inside the window:
// DevTools can point past the window's edge, a real pointer (Linux, a user) can't.
const fitThirtySeconds = async (clip) => {
  for (let i = 0; i < 30; i++) {
    const box = await clipRect(clip.id);
    if (box.left + (30 * box.width) / clip.length < (await app.evaluate("innerWidth")) - 20) return box.width / clip.length;
    await app.call("Input.dispatchMouseEvent", { type: "mouseWheel", x: box.left + 20, y: box.top + 40, deltaX: 0, deltaY: 300, modifiers: CTRL });
    await sleep(150);
  }
  throw new Error("Couldn't zoom out far enough for the drags to fit in the window.");
};
const pps = await fitThirtySeconds(a);

// ---- Repeated paste and held keys ----------------------------------------------
let r = await clipRect(a.id);
await click(r.left + r.width / 2, r.top + 40);
await key("c", "KeyC", 67, CTRL);
await key("v", "KeyV", 86, CTRL);
await key("v", "KeyV", 86, CTRL);
s = await state();
check("pasting twice without moving the playhead lays the copies end to end", JSON.stringify(starts(s, 0)) === "[0,4,8,16]", JSON.stringify(starts(s, 0)));
// Holding Ctrl+V: the press pastes, the key's auto-repeats while it's held don't.
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "v", code: "KeyV", windowsVirtualKeyCode: 86, modifiers: CTRL });
for (let i = 0; i < 3; i++)
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "v", code: "KeyV", windowsVirtualKeyCode: 86, modifiers: CTRL, autoRepeat: true });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "v", code: "KeyV", windowsVirtualKeyCode: 86, modifiers: CTRL });
await sleep(350);
s = await state();
check("a held (auto-repeating) Ctrl+V pastes once", s.tracks[0].clips.length === 5, JSON.stringify(starts(s, 0)));
await key("z", "KeyZ", 90, CTRL);
s = await state();
check("…and one Ctrl+Z takes it back", s.tracks[0].clips.length === 4, JSON.stringify(starts(s, 0)));

// ---- Ctrl-click and Shift-click -------------------------------------------------
r = await clipRect(a.id);
await click(r.left + r.width / 2, r.top + 40);
r = await clipRect(clipAt(s, 0, 8).id);
await click(r.left + r.width / 2, r.top + 40, CTRL);
check("Ctrl-click adds a clip to the selection", (await selectedCount()) === 2);
r = await clipRect(clipAt(s, 0, 4).id);
await click(r.left + r.width / 2, r.top + 40, 8 /* Shift */);
check("Shift-click adds one too", (await selectedCount()) === 3);
r = await clipRect(clipAt(s, 0, 8).id);
await click(r.left + r.width / 2, r.top + 40, CTRL);
check("Ctrl-click on a selected clip removes it from the selection", (await selectedCount()) === 2);

// ---- Drag a box over empty space -------------------------------------------------
const lane = await rectOf(".lane");
await drag(lane.left + 13 * pps, lane.top + 20, lane.left + 1 * pps, lane.top + 50);
check("dragging a box from empty space selects the clips it touches", (await selectedCount()) === 3, `selected=${await selectedCount()}`);

// ---- Group move: one drag, one undo step ------------------------------------------
r = await clipRect(clipAt(s, 0, 4).id);
await drag(r.left + 30, r.top + 40, r.left + 30 + 24 * pps, r.top + 40);
s = await state();
check("dragging one selected clip moves the whole selection", JSON.stringify(starts(s, 0)) === "[16,24,28,32]", JSON.stringify(starts(s, 0)));
await key("z", "KeyZ", 90, CTRL);
s = await state();
check("one Ctrl+Z puts the whole group back", JSON.stringify(starts(s, 0)) === "[0,4,8,16]", JSON.stringify(starts(s, 0)));

// ---- Group delete and undo ----------------------------------------------------------
await drag(lane.left + 13 * pps, lane.top + 20, lane.left + 1 * pps, lane.top + 50);
await key("Delete", "Delete", 46);
s = await state();
check("Delete removes every selected clip", JSON.stringify(starts(s, 0)) === "[16]", JSON.stringify(starts(s, 0)));
await key("z", "KeyZ", 90, CTRL);
s = await state();
check("one Ctrl+Z brings them all back", JSON.stringify(starts(s, 0)) === "[0,4,8,16]", JSON.stringify(starts(s, 0)));

// ---- Group copy across two tracks keeps spacing and tracks --------------------------
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Drums.wav")], start: 0 });
await sleep(300);
s = await state();
const b = clipAt(s, 1, 0);
// Copy with the playhead at 0, then move it to 12 s: a paste goes to the playhead once it has
// moved since the copy (else after the copies). Where the box drag left it depends on the zoom.
const ruler = await rectOf(".ruler");
await click(ruler.left + 1, ruler.top + ruler.height / 2);
r = await clipRect(clipAt(s, 0, 0).id);
await click(r.left + r.width / 2, r.top + 40);
r = await clipRect(b.id);
await click(r.left + r.width / 2, r.top + 40, CTRL);
await key("c", "KeyC", 67, CTRL);
await click(ruler.left + 12 * pps, ruler.top + ruler.height / 2);
await key("v", "KeyV", 86, CTRL);
s = await state();
check("pasting two clips from two tracks keeps them on two tracks, at the playhead",
      starts(s, 0).includes(12) && starts(s, 1).includes(12), `${JSON.stringify(starts(s, 0))} ${JSON.stringify(starts(s, 1))}`);
check("the pasted clips are selected", (await selectedCount()) === 2);
await key("d", "KeyD", 68, CTRL);
s = await state();
check("Ctrl+D duplicates the whole selection after it", starts(s, 0).filter((x) => x === 16).length === 2 && starts(s, 1).includes(16),
      `${JSON.stringify(starts(s, 0))} ${JSON.stringify(starts(s, 1))}`);

// ---- Magnetic edges: a clip dragged near another's edge sticks to it -----------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Drums.wav")], start: 0 });
s = await state();
const first = s.tracks[0].clips[0];
await app.send({ type: "clip.copy", id: first.id });
const pasted = await app.send({ type: "clip.paste", trackId: s.tracks[0].id, start: 13.07 }); // off the grid
await sleep(300);
const pps2 = await fitThirtySeconds(first); // a new song may start at another zoom
r = await clipRect(first.id);
// Drop the first clip so its end lands 0.07 s (< 10 px) before the off-grid clip's start.
await drag(r.left + 30, r.top + 40, r.left + 30 + 9 * pps2, r.top + 40);
s = await state();
const moved = s.tracks[0].clips.find((c) => c.id === first.id);
check("a dragged clip's end sticks to the next clip's start", Math.abs(moved.start + moved.length - 13.07) < 1e-3, `start=${moved.start}`);
r = await clipRect(pasted.id);
await drag(r.left + 30, r.top + 40, r.left + 30 + 6 * pps2, r.top + 40, 1 /* Alt */);
s = await state();
check("Alt moves freely (no snapping)", Math.abs(s.tracks[0].clips.find((c) => c.id === pasted.id).start - 19.07) < 0.05);

// ---- Piano roll: quantize and lengthening the clip --------------------------------
await app.send({ type: "project.new", discardChanges: true });
const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const spb = 60 / (await state()).bpm;
const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 4 * spb });
await app.send({ type: "clip.setNotes", id: c.id, notes: [
  { pitch: 60, start: 0.07, length: 0.9, velocity: 100 },
  { pitch: 64, start: 1.13, length: 0.8, velocity: 100 },
] });
await sleep(400);
r = await clipRect(c.id);
await click(r.left + 20, r.top + 40, 0, 2);
await sleep(500);
check("piano roll shows the snap grid", /Grid 1\/\d+/.test(await app.evaluate(`document.querySelector('.piano-roll-grid')?.textContent ?? ''`)));
await key("q", "KeyQ", 81);
s = await state();
const notes = s.tracks[0].clips[0].notes;
check("Q with nothing selected quantizes every note's start and end",
      notes.every((n) => Math.abs(n.start * 4 - Math.round(n.start * 4)) < 1e-6 && Math.abs((n.start + n.length) * 4 - Math.round((n.start + n.length) * 4)) < 1e-6),
      JSON.stringify(notes));
check("Q says what it did", /Quantized 2 notes/.test(await app.evaluate(`document.querySelector('.notice')?.textContent ?? ''`)));
await key("q", "KeyQ", 81);
check("Q on notes already on the grid says so", /already on the/.test(await app.evaluate(`document.querySelector('.notice')?.textContent ?? ''`)));

const grid = await rectOf(".pr-grid");
const pxPerBeat = await app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.pr-grid')).getPropertyValue('--beat'))`);
await click(grid.left + 5.0 * pxPerBeat + 2, grid.top + (127 - 67) * 14 + 7); // beat 5: past the 4-beat clip
s = await state();
const clip = s.tracks[0].clips[0];
check("drawing a note past the clip's end lengthens the clip to that bar", Math.abs(clip.length - 8 * spb) < 1e-3, `length=${clip.length / spb} beats`);
await key("z", "KeyZ", 90, CTRL);
s = await state();
check("one Ctrl+Z removes the note and restores the length",
      s.tracks[0].clips[0].notes.length === 2 && Math.abs(s.tracks[0].clips[0].length - 4 * spb) < 1e-3);

const end = await rectOf(".pr-clip-end");
await drag(end.left + end.width / 2, end.top + 8, grid.left + 12 * pxPerBeat, end.top + 8);
s = await state();
check("dragging the clip-end marker in the ruler lengthens the clip", Math.abs(s.tracks[0].clips[0].length - 12 * spb) < 1e-3,
      `length=${s.tracks[0].clips[0].length / spb} beats`);
await key("Escape", "Escape", 27);
await key("Escape", "Escape", 27);

// ---- S cuts several clips as one undo step; with nothing selected, all under the playhead ------------
await app.send({ type: "project.new", discardChanges: true });
const drums = path.join(scratch, "media", "Drums.wav");
const under = [];
for (let i = 0; i < 3; i++) under.push((await app.send({ type: "track.add", kind: "instrument", preset: "keys" })).id);
for (const id of under.slice(0, 2)) await app.send({ type: "clip.addMidi", trackId: id, start: 0, length: 8 });
await app.send({ type: "clip.addMidi", trackId: under[2], start: 40, length: 8 });
await sleep(400);
const counts = async () => (await state()).tracks.map((t) => t.clips.length).join();
s = await state();
const box0 = await clipRect(s.tracks[0].clips[0].id);
const ruler2 = await rectOf(".ruler");
await click(ruler2.left + box0.width / 2, ruler2.top + ruler2.height / 2); // the playhead, inside the first two
await key("Escape", "Escape", 27);
await key("s", "KeyS", 83);
check("S with nothing selected splits every clip under the playhead", (await selectedCount()) === 0 && (await counts()) === "2,2,1", await counts());
await key("z", "KeyZ", 90, CTRL);
check("one Ctrl+Z puts them all back", (await counts()) === "1,1,1", await counts());
await click(box0.left + 20, box0.top + 40);
await key("s", "KeyS", 83);
check("with one selected, only that one", (await counts()) === "2,1,1", await counts());

// ---- An audio track still named by the app takes its first file's name ----------------------------
await app.send({ type: "project.new", discardChanges: true });
const plain = await app.send({ type: "track.add", kind: "audio" });
const named = await app.send({ type: "track.add", kind: "audio" });
await app.send({ type: "track.rename", id: named.id, name: "Guitar" });
await app.send({ type: "project.import", paths: [drums], trackId: plain.id, start: 0 });
await app.send({ type: "project.import", paths: [drums], trackId: named.id, start: 0 });
s = await state();
check("an unnamed track takes its first file's name; one the user named keeps it", s.tracks.map((t) => t.name).join() === "Drums,Guitar", s.tracks.map((t) => t.name).join());
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Chord.wav")], trackId: plain.id, start: 20 });
check("a later file doesn't rename it", (await state()).tracks[0].name === "Drums");
await app.send({ type: "project.new", discardChanges: true });

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
