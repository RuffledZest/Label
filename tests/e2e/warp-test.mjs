// Time and pitch step 5: warp markers. Double-click an audio clip's waveform to pin that moment;
// drag a marker's handle to move where it plays (the audio either side stretches); arrow keys
// nudge it, double-click or Delete removes it; the clip's ▾ menu removes them all. The unit tests
// (WarpMarkerTests) measure where the audio lands; this checks the window and its commands.
// Usage: node warp-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "warp");
fs.mkdirSync(scratch, { recursive: true });
const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const state = async () => (await app.send({ type: "project.state" })).state;
const clipOf = async (id) => (await state()).tracks.flatMap((t) => t.clips).find((c) => c.id === id);
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 50) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};
const mouse = (type, x, y, buttons, modifiers = 0, clickCount = 1) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, modifiers, clickCount });
const click = async (x, y) => { await mouse("mousePressed", x, y, 1); await mouse("mouseReleased", x, y, 0); };
const doubleClick = async (x, y) => {
  await mouse("mouseMoved", x, y, 0);
  await mouse("mousePressed", x, y, 1, 0, 1);
  await mouse("mouseReleased", x, y, 0, 0, 1);
  await mouse("mousePressed", x, y, 1, 0, 2);
  await mouse("mouseReleased", x, y, 0, 0, 2);
  await sleep(300);
};
const drag = async (x0, y, x1, modifiers = 0) => {
  await mouse("mouseMoved", x0, y, 0, modifiers);
  await mouse("mousePressed", x0, y, 1, modifiers);
  for (let i = 1; i <= 8; i++) {
    await mouse("mouseMoved", x0 + ((x1 - x0) * i) / 8, y, 1, modifiers);
    await sleep(16);
  }
  await mouse("mouseReleased", x1, y, 0, modifiers);
  await sleep(300);
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
};
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const near = (a, b, tolerance) => Math.abs(a - b) <= tolerance;
const markersOf = async (id) => (await clipOf(id))?.warp ?? [];
const handle = (id) => `.clip[data-clip-id="${id}"] .clip-warp-handle`;

/** Clicks every half second for 4 s (eight beats at 120 BPM). */
function writeClicks(file) {
  const rate = 48000, n = rate * 4;
  const buf = Buffer.alloc(44 + n * 2);
  buf.write("RIFF", 0); buf.writeUInt32LE(36 + n * 2, 4); buf.write("WAVE", 8);
  buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(1, 22);
  buf.writeUInt32LE(rate, 24); buf.writeUInt32LE(rate * 2, 28); buf.writeUInt16LE(2, 32); buf.writeUInt16LE(16, 34);
  buf.write("data", 36); buf.writeUInt32LE(n * 2, 40);
  for (let i = 0; i < n; i++) {
    const t = (i / rate) % 0.5;
    buf.writeInt16LE(t < 0.001 ? Math.round(0.9 * 32767 * Math.sin(2 * Math.PI * 2000 * t)) : 0, 44 + i * 2);
  }
  fs.writeFileSync(file, buf);
  return file;
}

/** Opens the clip's ▾ menu and chooses the item that starts with `label`. */
async function choose(id, label) {
  const clipRect = await rectOf(`.clip[data-clip-id="${id}"]`);
  await mouse("mouseMoved", clipRect.x + clipRect.width / 2, clipRect.y + clipRect.height / 2, 0);
  await sleep(200);
  const menuButton = await rectOf(`.clip[data-clip-id="${id}"] .clip-menu-button`);
  await click(menuButton.x + menuButton.width / 2, menuButton.y + menuButton.height / 2);
  await sleep(200);
  const item = await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.trim().startsWith(${JSON.stringify(label)}))?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (!item) return false;
  await click(item.x + item.width / 2, item.y + item.height / 2);
  await sleep(300);
  return true;
}

try {
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  await app.send({ type: "tempo.set", bpm: 120 });
  const imported = await app.send({ type: "project.import", paths: [writeClicks(path.join(scratch, "Clicks.wav"))], start: 0 });
  const id = imported.clipIds?.[0];
  let c = await clipOf(id);
  check("a click track comes in unwarped, playing as recorded", imported.ok && !!c && c.warp.length === 0 && !c.followTempo, JSON.stringify(c && { warp: c.warp, followTempo: c.followTempo }));
  await waitFor(async () => (await clipOf(id))?.peaks.ready, 8000);

  // A zoom where the 4 s clip is 320-640 px wide (an earlier suite can leave the song zoomed out).
  const pxPerSecond = async () => (await rectOf(`.clip[data-clip-id="${id}"]`)).width / c.length;
  for (let i = 0; i < 30 && (await pxPerSecond()) < 80; i++) {
    await app.evaluate(`document.querySelector('button[aria-label="Zoom in"]')?.click(); true`);
    await sleep(150);
  }
  for (let i = 0; i < 30 && (await pxPerSecond()) > 160; i++) {
    await app.evaluate(`document.querySelector('button[aria-label="Zoom out"]')?.click(); true`);
    await sleep(150);
  }
  await app.evaluate(`(() => { const a = document.querySelector(".arrange"); if (a) a.scrollLeft = 0; return true; })()`);
  await sleep(200);
  const pps = await pxPerSecond();
  let r = await rectOf(`.clip[data-clip-id="${id}"]`);
  const y = r.y + r.height * 0.6;

  // A clip that doesn't follow the tempo: a double-click adds nothing (it would turn following
  // on), and says how to.
  await doubleClick(r.x + 1.0 * pps, y);
  const notice = await app.evaluate(`document.querySelector('.notice')?.textContent ?? ""`);
  check("double-clicking a clip that doesn't follow the tempo adds no marker and says why",
    (await markersOf(id)).length === 0 && !(await clipOf(id)).followTempo && /Follow Tempo/.test(notice), JSON.stringify({ notice }));
  await app.evaluate(`document.querySelector('.notice .notice-close')?.click(); true`);
  const followed = await app.send({ type: "clip.setFollowTempo", id, on: true });
  await sleep(300);
  r = await rectOf(`.clip[data-clip-id="${id}"]`);

  // Following: double-click the waveform 1 s in: a marker there, where it plays now.
  await doubleClick(r.x + 1.0 * pps, y);
  let m = await markersOf(id);
  c = await clipOf(id);
  check("double-clicking the waveform adds a warp marker at that moment of the file", m.length === 1 && near(m[0].source, 1.0, 2 / pps) && near(m[0].at, m[0].source, 1e-6),
    JSON.stringify(m));
  check("…and nothing moves (the clip still plays at its own tempo)", followed.ok && c.followTempo && near(c.bpm, 120, 0.01) && near(c.length, 4, 0.001),
    JSON.stringify({ followTempo: c.followTempo, bpm: c.bpm, length: c.length }));
  check("…as one undo step", c && (await state()).undoName === "Add Warp Marker", (await state()).undoName);
  let h = await rectOf(handle(id));
  check("its handle sits on the bottom edge where it was clicked", !!h && near(h.x + h.width / 2, r.x + m[0].at * pps, 2) && near(h.y + h.height, r.y + r.height, 4),
    JSON.stringify({ handle: h && h.x + h.width / 2, want: r.x + m[0].at * pps }));
  await shot(app, "warp-added");

  // Drag it half a second right: the file's 1 s now plays at 1.5 s.
  await drag(h.x + h.width / 2, h.y + h.height / 2, h.x + h.width / 2 + 0.5 * pps);
  m = await markersOf(id);
  check("dragging the handle moves where that moment plays", m.length === 1 && near(m[0].at, 1.5, 0.02) && near(m[0].source, 1.0, 2 / pps), JSON.stringify(m));
  check("…as one undo step", (await state()).undoName === "Move Warp Marker", (await state()).undoName);
  check("…and the clip keeps its length (the file's end stays put)", near((await clipOf(id)).length, 4, 0.001));
  await shot(app, "warp-dragged");

  // Far right: it stops where the 3 s of file after it would play at 4x (at 3.25 s).
  h = await rectOf(handle(id));
  await drag(h.x + h.width / 2, h.y + h.height / 2, h.x + h.width / 2 + 3 * pps);
  m = await markersOf(id);
  check("a drag past the limit stops where the stretch after it plays at 4x", near(m[0].at, 3.25, 0.02), JSON.stringify(m));
  await app.send({ type: "edit.undo" });
  check("undo puts it back at 1.5 s", near((await markersOf(id))[0]?.at ?? 0, 1.5, 0.02), JSON.stringify(await markersOf(id)));

  // The keyboard: arrows nudge 10 ms, Delete removes.
  await app.evaluate(`document.querySelector(${JSON.stringify(handle(id))})?.focus(); true`);
  const beforeNudge = (await markersOf(id))[0]?.at ?? 0; // the drag lands within a pixel of 1.5
  await key("ArrowLeft", "ArrowLeft", 37);
  await sleep(300);
  check("Left arrow moves a focused marker 10 ms earlier", near((await markersOf(id))[0]?.at ?? 0, beforeNudge - 0.01, 0.002), JSON.stringify(await markersOf(id)));

  // A second marker, then double-click the first's handle: it goes.
  r = await rectOf(`.clip[data-clip-id="${id}"]`);
  await doubleClick(r.x + 3.0 * pps, y);
  check("a second marker comes in order", (await markersOf(id)).length === 2 && (await markersOf(id))[1].at > (await markersOf(id))[0].at, JSON.stringify(await markersOf(id)));
  h = await rectOf(handle(id));
  await doubleClick(h.x + h.width / 2, h.y + h.height / 2);
  m = await markersOf(id);
  check("double-clicking a handle removes that marker", m.length === 1 && m[0].source > 2, JSON.stringify(m));
  check("…as one undo step", (await state()).undoName === "Remove Warp Marker", (await state()).undoName);
  await app.send({ type: "edit.undo" });
  check("undo brings it back", (await markersOf(id)).length === 2);

  // A warped clip can't be reversed; the menu removes them all.
  const reversed = await app.send({ type: "clip.reverse", id });
  check("reversing a warped clip is refused, saying why", !reversed.ok && /warp markers/.test(reversed.error ?? ""), reversed.error);
  check("Remove Warp Markers in the clip's menu", await choose(id, "Remove Warp Markers"));
  check("…removes them all", (await markersOf(id)).length === 0 && (await rectOf(handle(id))) === null, JSON.stringify(await markersOf(id)));
  check("…as one undo step", (await state()).undoName === "Remove Warp Markers", (await state()).undoName);

  // Play as Recorded drops them too (Tracktion warps only clips that follow the tempo).
  await app.send({ type: "edit.undo" });
  check("undo brings both back", (await markersOf(id)).length === 2);
  await app.send({ type: "clip.setFollowTempo", id, on: false });
  c = await clipOf(id);
  check("Play as Recorded drops the warp markers", !c.followTempo && c.warp.length === 0, JSON.stringify({ followTempo: c.followTempo, warp: c.warp }));
  await app.send({ type: "edit.undo" });
  check("…and its undo brings them back, following the tempo", (await clipOf(id)).followTempo && (await markersOf(id)).length === 2);

  // Delete on a focused handle.
  await app.evaluate(`document.querySelector(${JSON.stringify(handle(id))})?.focus(); true`);
  await key("Delete", "Delete", 46);
  await sleep(300);
  check("Delete removes a focused marker", (await markersOf(id)).length === 1, JSON.stringify(await markersOf(id)));

  // Refusals reach the window as a notice: a marker on top of another.
  const again = await app.send({ type: "clip.warp", id, add: (await markersOf(id))[0].source + 0.002 });
  check("a marker on top of another is refused", !again.ok && /already/.test(again.error ?? ""), again.error);

  // The hits found in the file, offered on the selected clip: every click inside the file (not
  // the one at 0 s, where a marker can't go), less those where a marker is. A click on one makes it
  // a marker exactly on its click.
  await app.send({ type: "clip.warp", id, clear: true });
  r = await rectOf(`.clip[data-clip-id="${id}"]`);
  await click(r.x + 0.25 * pps, r.y + r.height * 0.4); // selects it
  const offerSel = `.clip[data-clip-id="${id}"] .clip-warp-offer-handle`;
  const offers = () => app.evaluate(`JSON.stringify([...document.querySelectorAll(${JSON.stringify(offerSel)})].map(e => { const b = e.getBoundingClientRect(); return b.x + b.width / 2; }))`).then(JSON.parse);
  // They are drawn where the cleared markers had them until the window has the clip as it is now.
  const onTheClicks = (all) => all.length === 7 && all.every((x, i) => near(x, r.x + (i + 1) * 0.5 * pps, 2));
  await waitFor(async () => onTheClicks(await offers()), 8000);
  let xs = await offers();
  check("a selected clip that follows the tempo offers its 7 clicks inside the file as markers", onTheClicks(xs),
    JSON.stringify({ xs: xs.map((x) => Math.round(x - r.x)), pps }));
  await shot(app, "warp-offers");
  const before = await clipOf(id);
  const offerRect = await rectOf(offerSel); // the first: the click at 0.5 s
  await click(offerRect.x + offerRect.width / 2, offerRect.y + offerRect.height * 0.75);
  await sleep(300);
  m = await markersOf(id);
  check("clicking an offered hit makes it a marker, on its click to the millisecond", m.length === 1 && near(m[0].source, 0.5, 0.001) && near(m[0].at, 0.5, 0.001), JSON.stringify(m));
  check("…as one undo step, without moving the clip", (await state()).undoName === "Add Warp Marker" && (await clipOf(id)).start === before.start, (await state()).undoName);
  xs = await offers();
  check("…and that hit isn't offered any more", xs.length === 6 && !xs.some((x) => near(x, r.x + 0.5 * pps, 2)), JSON.stringify(xs.map((x) => Math.round(x - r.x))));
  await app.send({ type: "clip.setFollowTempo", id, on: false });
  await sleep(300);
  check("a clip playing as recorded offers none", (await offers()).length === 0);
  const hits = await app.send({ type: "clip.transients", id });
  check("clip.transients gives the hits in the file, in seconds", hits.ok && hits.times.length === 8 && hits.times.every((t, i) => near(t, i * 0.5, 0.001)), JSON.stringify(hits));
} finally {
  await app.send({ type: "project.new", discardChanges: true });
}

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
