// Clips that repeat: the top of a clip's end dragged out, Ctrl+L, the menu, the piano roll on one
// pass, trimming, splitting, separating, saving and opening again.
// Usage: node repeat-test.mjs   (expects the app already running with the DevTools port)
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const mouse = (type, x, y, buttons, modifiers = 0, clickCount = 1, button = "left") =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button, buttons, clickCount, modifiers });
const click = async (x, y, clickCount = 1) => {
  for (let n = 1; n <= clickCount; n++) {
    await mouse("mousePressed", x, y, 1, 0, n);
    await mouse("mouseReleased", x, y, 0, 0, n);
  }
  await sleep(300);
};
async function drag(x1, y1, x2, modifiers = 0) {
  await mouse("mouseMoved", x1, y1, 0, modifiers);
  await mouse("mousePressed", x1, y1, 1, modifiers);
  for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 8, y1, 1, modifiers);
  await mouse("mouseReleased", x2, y1, 0, modifiers);
  await sleep(400);
}
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(350);
};
const CTRL = 2, ALT = 1;
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const near = (a, b, by = 0.02) => Math.abs(a - b) < by;
const joints = (id) => app.evaluate(`document.querySelectorAll('[data-clip-id="${id}"] .clip-joint').length`);
const waitRect = async (sel) => {
  for (let i = 0; i < 50; i++) {
    const r = await rectOf(sel);
    if (r) return r;
    await sleep(100);
  }
  throw new Error(`Nothing at ${sel}`);
};
const choose = async (id, text) => {
  const r = await rectOf(`[data-clip-id="${id}"]`);
  await mouse("mousePressed", r.left + 30, r.top + 45, 2, 0, 1, "right");
  await mouse("mouseReleased", r.left + 30, r.top + 45, 0, 0, 1, "right");
  await sleep(300);
  const item = JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role=menuitem]")].find((b) => b.textContent.startsWith(${JSON.stringify(text)}))?.getBoundingClientRect() ?? null)`));
  if (!item) throw new Error(`No ${text} in the menu`);
  await click(item.left + 20, item.top + item.height / 2);
};

// ---- A MIDI clip, dragged ------------------------------------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const part = await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 2 }); // a bar at 120
await app.send({ type: "clip.setNotes", id: part.id, notes: [{ pitch: 60, start: 0, length: 1, velocity: 100 }, { pitch: 64, start: 2, length: 1, velocity: 100 }] });
let r = await waitRect(`[data-clip-id="${part.id}"]`);
const pps = r.width / 2;
await drag(r.right - 3, r.top + 15, r.right - 3 + 3 * pps, ALT);
let s = await state();
let clip = s.tracks[0].clips[0];
check("dragging the top of a clip's end repeats it", near(clip.length, 5) && near(clip.loop?.length ?? 0, 4) && clip.loop.start === 0, JSON.stringify([clip.length, clip.loop]));
check("a line shows where each repeat starts", (await joints(part.id)) === 2, String(await joints(part.id)));
await shot(app, "repeat-midi");
r = await rectOf(`[data-clip-id="${part.id}"]`);
await drag(r.right - 3, r.top + 45, r.right - 3 + 2 * pps, ALT);
clip = (await state()).tracks[0].clips[0];
check("its end goes on repeating it, dragged anywhere", near(clip.length, 7) && near(clip.loop?.length ?? 0, 4), JSON.stringify([clip.length, clip.loop]));

// ---- One pass in the piano roll -------------------------------------------------------------------------
r = await rectOf(`[data-clip-id="${part.id}"]`);
await click(r.left + 30, r.top + 45, 2);
await waitRect(".piano-roll");
const beatPx = async () => app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.pr-grid')).getPropertyValue('--beat'))`);
const grid = await rectOf(".pr-grid");
const playheadAt = async (time) => {
  await app.send({ type: "transport.seek", time });
  await sleep(400);
  const x = await app.evaluate(`document.querySelector(".pr-playhead").getBoundingClientRect().left`);
  return (x - (await rectOf(".pr-grid")).left) / (await beatPx());
};
const inFirst = await playheadAt(0.5), inThird = await playheadAt(4.5);
check("the playhead goes round in the one pass shown", near(inFirst, 1, 0.1) && near(inThird, 1, 0.1), `${inFirst} ${inThird}`);
// Playing, across the end of a pass: both lines where the song is, as drawn on screen, frame by frame.
await app.send({ type: "transport.seek", time: 3 });
await app.evaluate(`window.__lines = []; window.__song = { at: 0, position: 0, playing: false };
  window.__JUCE__.backend.addEventListener("transport.tick", (t) => { window.__song = { ...t, at: performance.now() }; });
  (function look() {
    const s = window.__song, x = (sel) => document.querySelector(sel).getBoundingClientRect().left;
    if (s.playing) window.__lines.push([s.position + (performance.now() - s.at) / 1000, x(".pr-playhead") - x(".pr-grid"), x(".playhead") - x('[data-clip-id="${part.id}"]')]);
    window.__look = requestAnimationFrame(look);
  })(); true`);
await app.send({ type: "transport.play" });
await sleep(2500);
await app.send({ type: "transport.stop" });
const lines = (await app.evaluate("cancelAnimationFrame(window.__look), window.__lines")).slice(5);
const beatWidth = await beatPx();
const offBy = (got, want) => Math.abs(got - want);
// A tick may be late by a few frames on a busy PC, so a few looks may be off; a line that slides or stops is off for many.
const offInEditor = lines.filter(([time, x]) => offBy(x / beatWidth, (time * 2) % 4) > 0.2).length;
const offInSong = lines.filter(([time, , x]) => offBy(x / pps, time) > 0.1).length;
const passed = lines.some(([time]) => time < 3.9) && lines.some(([time]) => time > 4.3);
check("while playing, both playheads are where the song is, into the next pass too", passed && offInEditor < lines.length * 0.08 && offInSong < lines.length * 0.05,
  `${lines.length} looks, ${offInEditor} and ${offInSong} off`);
check("its end isn't a handle there", (await rectOf(".pr-clip-end")) === null);
await click(grid.left + 1.1 * (await beatPx()), grid.top + (127 - 62) * 14 + 7);
s = await state();
clip = s.tracks[0].clips[0];
check("a note added there is in the clip, which keeps its length", clip.notes.length === 3 && near(clip.length, 7), JSON.stringify([clip.notes.length, clip.length]));
await key("Escape", "Escape", 27);
await key("Escape", "Escape", 27);

// ---- The menu: separate, and Ctrl+Z ---------------------------------------------------------------------
await choose(part.id, "Separate Repeats");
s = await state();
check("Separate Repeats makes a clip of each", s.tracks[0].clips.length === 4 && s.tracks[0].clips.every((c) => !c.loop && c.notes.length === 3), s.tracks[0].clips.map((c) => [c.start, c.length]).join(" | "));
await app.send({ type: "edit.undo" });
s = await state();
check("...as one undo step", s.tracks[0].clips.length === 1 && near(s.tracks[0].clips[0].loop?.length ?? 0, 4));
await choose(part.id, "Stop Repeating");
clip = (await state()).tracks[0].clips[0];
check("Stop Repeating leaves one pass", !clip.loop && near(clip.length, 2), String(clip.length));

// ---- Ctrl+L ----------------------------------------------------------------------------------------------
await app.send({ type: "clip.addMidi", trackId: keys.id, start: 8, length: 2 });
await sleep(300);
await key("l", "KeyL", 76, CTRL);
clip = (await state()).tracks[0].clips.find((c) => c.id === part.id);
check("Ctrl+L repeats the selected clip up to the next one", near(clip.length, 8) && !!clip.loop, JSON.stringify([clip.length, clip.loop]));
await app.send({ type: "clip.split", id: part.id, time: 5 });
s = await state();
const right = s.tracks[0].clips.find((c) => near(c.start, 5));
check("split in the middle of a repeat, the right part goes on from there", near(right?.length ?? 0, 3) && near(right?.loop?.phase ?? 0, 2), JSON.stringify(right?.loop));

// ---- Audio, and saving -----------------------------------------------------------------------------------
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Drums.wav")], start: 0 });
s = await state();
const drums = s.tracks[1].clips[0];
await app.send({ type: "clip.trim", id: drums.id, start: 0, length: 1.5, offset: 0.25 }); // wide enough for edges to grab
await sleep(400);
r = await waitRect(`[data-clip-id="${drums.id}"]`);
await drag(r.right - 3, r.top + 15, r.right - 3 + 3 * pps, ALT);
clip = (await state()).tracks[1].clips[0];
check("an audio clip repeats the part it plays", near(clip.length, 4.5) && near(clip.loop?.start ?? 0, 0.25) && near(clip.loop?.length ?? 0, 1.5), JSON.stringify([clip.length, clip.loop]));
r = await rectOf(`[data-clip-id="${drums.id}"]`);
await drag(r.left + 3, r.top + 45, r.left + 3 + 0.25 * pps, ALT);
clip = (await state()).tracks[1].clips[0];
check("its start trims into the first pass", near(clip.start, 0.25, 0.04) && near(clip.loop?.phase ?? 0, clip.start), JSON.stringify([clip.start, clip.loop]));
await app.send({ type: "clip.move", id: drums.id, start: 2 });
await app.send({ type: "clip.trim", id: drums.id, start: 1, length: clip.length + 1, offset: clip.loop.phase - 1 });
const pulled = (await state()).tracks[1].clips[0];
check("...and back past it, into the end of a pass before", near(pulled.start, 1) && near(pulled.loop?.phase ?? 0, clip.loop.phase + 0.5), JSON.stringify(pulled.loop));
const refused = await app.send({ type: "clip.reverse", id: drums.id });
check("what it can't do while it repeats says why", !refused.ok && refused.error.includes("Stop Repeating"), refused.error);
await shot(app, "repeat-audio");

const saved = path.join(scratch, "Repeats.label");
await app.send({ type: "project.saveAs", path: saved });
const before = (await state()).tracks.map((t) => t.clips.map((c) => [c.start, c.length, c.loop ?? null]));
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.open", path: saved, discardChanges: true });
await sleep(500);
const after = (await state()).tracks.map((t) => t.clips.map((c) => [c.start, c.length, c.loop ?? null]));
const rounded = (x) => JSON.stringify(x, (_, v) => (typeof v === "number" ? Math.round(v * 1e4) / 1e4 : v));
check("saved and opened again, they repeat as they did", rounded(before) === rounded(after), rounded(after));
await app.send({ type: "project.new", discardChanges: true });

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
