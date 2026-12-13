import { fileURLToPath } from "node:url";
// Slip, ripple and nudge (arranging step 5): the Ripple switch, a moved, trimmed or deleted clip
// taking what follows along (one undo step), a paste or duplicate going in as an insert, other
// tracks staying put, ← / → nudging the
// selection (Alt: 10 ms), Ctrl+Alt+drag slipping a clip's content, and the switch saved.
// Usage: node ripple-test.mjs   (expects the app already running with the DevTools port)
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
const mouse = (type, x, y, buttons, modifiers = 0) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount: 1, modifiers });
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(400);
};
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 100) {
    if (await fn()) return true;
    await sleep(100);
  }
  return false;
};
const r2 = (x) => Math.round(x * 100) / 100;
/** "0-2 4-6": a track's clips by start, in seconds. */
const clipsOf = (s, name) =>
  s.tracks.find((t) => t.name === name).clips
    .map((c) => [c.start, c.length])
    .sort((a, b) => a[0] - b[0])
    .map(([start, length]) => `${r2(start)}-${r2(start + length)}`)
    .join(" ");
const lead = async () => clipsOf(await state(), "Lead");
const clipRect = (id) => app.evaluate(`JSON.stringify(document.querySelector('.clip[data-clip-id="${id}"]')?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const idAt = async (start) => (await state()).tracks.find((t) => t.name === "Lead").clips.find((c) => Math.abs(c.start - start) < 0.01)?.id;
const blur = () => app.evaluate(`document.activeElement?.blur(); true`);
async function drag(x1, y1, x2, y2, modifiers = 0) {
  await mouse("mousePressed", x1, y1, 1, modifiers);
  for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 8, y1 + ((y2 - y1) * i) / 8, 1, modifiers);
  await mouse("mouseReleased", x2, y2, 0, modifiers);
  await sleep(500);
}
const click = async (x, y, modifiers = 0) => {
  await mouse("mousePressed", x, y, 1, modifiers);
  await mouse("mouseReleased", x, y, 0, modifiers);
  await sleep(300);
};

// ---- Lead: clips at 0-2, 4-6, 8-10 s (120 bpm: a bar is 2 s); Pad: one at 4-6 -------------------
await app.send({ type: "project.new", discardChanges: true });
const ids = {};
for (const name of ["Lead", "Pad"]) {
  const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
  await app.send({ type: "track.rename", id: t.id, name });
  ids[name] = t.id;
}
for (const start of [0, 4, 8]) await app.send({ type: "clip.addMidi", trackId: ids.Lead, start, length: 2 });
await app.send({ type: "clip.addMidi", trackId: ids.Pad, start: 4, length: 2 });
await waitFor(async () => (await lead()) === "0-2 4-6 8-10");
check("the song: Lead 0-2 4-6 8-10, Pad 4-6", (await lead()) === "0-2 4-6 8-10" && clipsOf(await state(), "Pad") === "4-6");

// ---- The Ripple switch ---------------------------------------------------------------------------------
const rippleButton = () => app.evaluate(`JSON.stringify(document.querySelector("button.ripple")?.getBoundingClientRect() ?? null)`).then(JSON.parse);
check("the transport bar has a Ripple switch, off", (await rippleButton()) !== null && (await state()).ripple === false);
{
  const b = await rippleButton();
  await click(b.left + b.width / 2, b.top + b.height / 2);
}
await waitFor(async () => (await state()).ripple === true);
check("clicking it turns ripple on", (await state()).ripple === true);
check("…without an undo step", !(await state()).canUndo || (await state()).undoName !== "Ripple");
await shot(app, "1-ripple-on");

// ---- Moving a clip takes what follows along ----------------------------------------------------------------
const first = await idAt(0);
// Zoomed in enough for the clips' trim handles (an earlier suite may have zoomed out).
for (let i = 0; i < 12 && (await clipRect(first)).width < 160; i++)
  await app.evaluate(`document.querySelector('button[aria-label="Zoom in"]')?.click(); true`), await sleep(150);
for (let i = 0; i < 12 && (await clipRect(first)).width > 320; i++)
  await app.evaluate(`document.querySelector('button[aria-label="Zoom out"]')?.click(); true`), await sleep(150);
await app.evaluate(`document.querySelector(".arrange").scrollLeft = 0; true`); // zooming keeps the middle in place
await sleep(300);
const r = await clipRect(first);
const pps = r.width / 2;
await drag(r.left + r.width / 2, r.top + r.height / 2, r.left + r.width / 2 + 2 * pps, r.top + r.height / 2);
await waitFor(async () => (await lead()) === "2-4 6-8 10-12");
check("dragging the first clip a bar later moves the two after it too", (await lead()) === "2-4 6-8 10-12", await lead());
check("…but not the other track's clip", clipsOf(await state(), "Pad") === "4-6", clipsOf(await state(), "Pad"));
check("…in one undo step", (await state()).undoName === "Move Clip", (await state()).undoName);
await app.send({ type: "edit.undo" });
await waitFor(async () => (await lead()) === "0-2 4-6 8-10");
check("undo puts all three back", (await lead()) === "0-2 4-6 8-10", await lead());

// ---- Trimming the end pushes or pulls what follows --------------------------------------------------------
{
  const middle = await clipRect(await idAt(4));
  const edgeX = middle.right - 3;
  await drag(edgeX, middle.top + middle.height / 2, edgeX - pps, middle.top + middle.height / 2);
}
await waitFor(async () => (await lead()) === "0-2 4-5 7-9");
check("trimming the middle clip's end 1 s shorter pulls the last one 1 s earlier", (await lead()) === "0-2 4-5 7-9", await lead());

// ---- Deleting closes the gap -------------------------------------------------------------------------------
{
  const firstNow = await clipRect(await idAt(0));
  await click(firstNow.left + firstNow.width / 2, firstNow.top + firstNow.height / 2);
}
await blur();
await key("Delete", "Delete", 46);
await waitFor(async () => (await lead()) === "2-3 5-7");
check("deleting the first clip moves the rest up by its length", (await lead()) === "2-3 5-7", await lead());
check("…in one undo step", (await state()).undoName === "Delete Clip", (await state()).undoName);

// ---- Nudging --------------------------------------------------------------------------------------------
{
  const c = await clipRect(await idAt(2));
  await click(c.left + c.width / 2, c.top + c.height / 2);
}
await blur();
const before = await lead();
await key("ArrowRight", "ArrowRight", 39);
await waitFor(async () => (await lead()) !== before);
const nudged = (await state()).tracks.find((t) => t.name === "Lead").clips.map((c) => c.start).sort((a, b) => a - b);
check("→ nudges the selected clip a grid step later (and ripple takes the next one along)", nudged[0] > 2.01 && nudged[0] < 2.6 && Math.abs(nudged[1] - 5 - (nudged[0] - 2)) < 0.001, (await lead()));
const afterStep = nudged[0];
await key("ArrowLeft", "ArrowLeft", 37, 1);
await waitFor(async () => {
  const s = (await state()).tracks.find((t) => t.name === "Lead").clips.map((c) => c.start).sort((a, b) => a - b);
  return Math.abs(s[0] - (afterStep - 0.01)) < 0.001;
});
const fine = (await state()).tracks.find((t) => t.name === "Lead").clips.map((c) => c.start).sort((a, b) => a - b)[0];
check("Alt+← nudges it 10 ms earlier", Math.abs(fine - (afterStep - 0.01)) < 0.001, String(fine));

// ---- With the piano roll open, the arrows are the editor's, not a nudge ---------------------------------------
{
  const startsNow = (await state()).tracks.find((t) => t.name === "Lead").clips.map((c) => c.start).sort((a, b) => a - b);
  const c = await clipRect((await state()).tracks.find((t) => t.name === "Lead").clips.sort((a, b) => a.start - b.start)[0].id);
  await mouse("mousePressed", c.left + c.width / 2, c.top + c.height / 2, 1);
  await mouse("mouseReleased", c.left + c.width / 2, c.top + c.height / 2, 0);
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x: c.left + c.width / 2, y: c.top + c.height / 2, button: "left", buttons: 1, clickCount: 2 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x: c.left + c.width / 2, y: c.top + c.height / 2, button: "left", buttons: 0, clickCount: 2 });
  await waitFor(() => app.evaluate(`!!document.querySelector(".piano-roll")`));
  await blur();
  await key("ArrowLeft", "ArrowLeft", 37);
  await sleep(300);
  const still = (await state()).tracks.find((t) => t.name === "Lead").clips.map((c) => c.start).sort((a, b) => a - b);
  check("with the piano roll open, ← doesn't move the clip", still.join() === startsNow.join(), `${startsNow} -> ${still}`);
  await key("Escape", "Escape", 27);
  await key("Escape", "Escape", 27);
  await waitFor(async () => !(await app.evaluate(`!!document.querySelector(".piano-roll")`)));
  const again = await clipRect((await state()).tracks.find((t) => t.name === "Lead").clips.sort((a, b) => a.start - b.start)[0].id);
  await click(again.left + again.width / 2, again.top + again.height / 2);
  await blur();
}

// ---- Ripple off: only the clip moves -----------------------------------------------------------------------
await app.send({ type: "edit.setRipple", on: false });
await waitFor(async () => (await state()).ripple === false);
const offBefore = (await state()).tracks.find((t) => t.name === "Lead").clips.map((c) => c.start).sort((a, b) => a - b);
await key("ArrowRight", "ArrowRight", 39);
await waitFor(async () => (await state()).tracks.find((t) => t.name === "Lead").clips.map((c) => c.start).sort((a, b) => a - b)[0] !== offBefore[0]);
const offAfter = (await state()).tracks.find((t) => t.name === "Lead").clips.map((c) => c.start).sort((a, b) => a - b);
check("with ripple off, a nudge moves only the selected clip", offAfter[0] > offBefore[0] && Math.abs(offAfter[1] - offBefore[1]) < 1e-6, `${offBefore} -> ${offAfter}`);

// ---- Slip: Ctrl+Alt+drag slides the content -------------------------------------------------------------------
{
  const lastId = (await state()).tracks.find((t) => t.name === "Lead").clips.sort((a, b) => b.start - a.start)[0].id;
  const before = (await state()).tracks.find((t) => t.name === "Lead").clips.find((c) => c.id === lastId);
  const c = await clipRect(lastId);
  await drag(c.left + c.width / 2, c.top + c.height / 2, c.left + c.width / 2 - pps / 2, c.top + c.height / 2, 2 | 1); // Ctrl+Alt
  await waitFor(async () => (await state()).tracks.find((t) => t.name === "Lead").clips.find((x) => x.id === lastId)?.offset > 0.1);
  const after = (await state()).tracks.find((t) => t.name === "Lead").clips.find((x) => x.id === lastId);
  check("Ctrl+Alt+drag left slips the content 0.5 s (offset), the clip stays put",
    Math.abs(after.offset - before.offset - 0.5) < 0.05 && Math.abs(after.start - before.start) < 1e-6 && Math.abs(after.length - before.length) < 1e-6,
    `offset ${before.offset} -> ${after.offset}, start ${before.start} -> ${after.start}`);
  check("…named Slip Clip in undo", (await state()).undoName === "Slip Clip", (await state()).undoName);
}

// ---- Paste and duplicate go in as inserts ------------------------------------------------------------------
await app.send({ type: "edit.setRipple", on: true });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
await app.send({ type: "track.rename", id: keys.id, name: "Keys" });
for (const start of [0, 4]) await app.send({ type: "clip.addMidi", trackId: keys.id, start, length: 2 });
const keysClips = async () => clipsOf(await state(), "Keys");
const padBefore = clipsOf(await state(), "Pad");
const firstKeys = (await state()).tracks.find((t) => t.name === "Keys").clips.find((c) => c.start < 0.01).id;
await app.send({ type: "clip.copy", id: firstKeys });
await app.send({ type: "clip.paste", trackId: keys.id, start: 0 });
check("pasting at 0 s pushes the track's clips 2 s later", (await keysClips()) === "0-2 2-4 6-8", await keysClips());
check("…not the other tracks'", clipsOf(await state(), "Pad") === padBefore, clipsOf(await state(), "Pad"));
check("…in one undo step", (await state()).undoName === "Paste Clip", (await state()).undoName);
const pasted = (await state()).tracks.find((t) => t.name === "Keys").clips.find((c) => c.start < 0.01).id;
const dup = await app.send({ type: "clip.duplicate", id: pasted });
check("duplicating the first clip puts the copy right after it and pushes the rest along", dup.ok && (await keysClips()) === "0-2 2-4 4-6 8-10", await keysClips());
await app.send({ type: "edit.undo" });
check("undo takes the copy out and the rest back", (await keysClips()) === "0-2 2-4 6-8", await keysClips());
// Cut two clips with one between them, paste back in place: the song is as it was.
const keysIds = async () => (await state()).tracks.find((t) => t.name === "Keys").clips.sort((a, b) => a.start - b.start).map((c) => c.id);
const [k0, , k2] = await keysIds(); // 0-2 and 6-8 (2-4 stays)
await app.send({ type: "clip.cut", ids: [k0, k2] });
check("cutting 0-2 and 6-8 closes both gaps", (await keysClips()) === "0-2", await keysClips());
await app.send({ type: "clip.paste", trackId: keys.id, start: 0 });
check("…and pasting back at 0 s puts every clip where it was, the one between them too", (await keysClips()) === "0-2 2-4 6-8", await keysClips());
await app.send({ type: "edit.setRipple", on: false });
await app.send({ type: "clip.duplicate", id: (await keysIds())[0] });
check("with ripple off, the copy lands on what's there and nothing moves", (await keysClips()) === "0-2 2-4 2-4 6-8", await keysClips());
await app.send({ type: "edit.undo" });

// ---- Saved with the song ------------------------------------------------------------------------------------
await app.send({ type: "edit.setRipple", on: true });
const bundle = path.join(scratch, "Ripple.label");
fs.rmSync(bundle, { recursive: true, force: true });
check("saved", (await app.send({ type: "project.saveAs", path: bundle })).ok);
await app.send({ type: "project.new", discardChanges: true });
check("a new song has ripple off", (await state()).ripple === false);
check("opened again", (await app.send({ type: "project.open", path: bundle })).ok);
await waitFor(async () => (await state()).ripple === true);
check("…with ripple on", (await state()).ripple === true);

const stray = await app.evaluate(`document.querySelector('.notice')?.textContent ?? ""`);
check("no error notices along the way", !/couldn't|error/i.test(stray), stray);

await app.send({ type: "project.new", discardChanges: true });
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
