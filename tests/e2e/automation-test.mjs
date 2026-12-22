import { fileURLToPath } from "node:url";
// Automation: A opens a Volume lane; click adds points, drag moves one (one undo step), Shift-drag
// bends a line, double-click deletes; the lane's menu switches it to Pan in place; a curve shapes
// the export; Touch mode records a mixer fader moved during playback; faders follow the curve while
// playing; playing never makes a saved song unsaved; lanes, curves and modes survive save/reopen.
// Usage: node automation-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const waitBox = async (js) => {
  for (let i = 0; i < 50; i++) {
    const b = await box(js);
    if (b) return b;
    await sleep(100);
  }
  return null;
};
const waitFor = async (fn, ms = 5000) => {
  for (let t = 0; t < ms; t += 100) {
    if (await fn()) return true;
    await sleep(100);
  }
  return false;
};
/** The playhead as the transport bar shows it, in seconds. */
const clock = async () => {
  const [m, sec] = (await app.evaluate(`document.querySelector(".position-clock").textContent`)).split(":").map(Number);
  return m * 60 + sec;
};
/** Waits for the playhead itself: an audio device can take its time to start. */
const playedTo = (seconds) => waitFor(async () => (await clock()) >= seconds, 15000);
const playFromStart = async () => {
  await app.send({ type: "transport.seek", time: 0 });
  await waitFor(async () => (await clock()) < 0.01); // not where the last playback ended
  await app.send({ type: "transport.play" });
};
const mouse = (type, x, y, extra = {}) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount: 1, ...extra });
const click = async (x, y, modifiers = 0) => {
  await mouse("mousePressed", x, y, { modifiers });
  await mouse("mouseReleased", x, y, { modifiers });
  await sleep(300);
};
const clickBox = (b) => click(b.left + b.width / 2, b.top + b.height / 2);
const drag = async (x0, y0, x1, y1, modifiers = 0, steps = 8) => {
  await mouse("mousePressed", x0, y0, { modifiers });
  for (let i = 1; i <= steps; i++) await mouse("mouseMoved", x0 + ((x1 - x0) * i) / steps, y0 + ((y1 - y0) * i) / steps, { modifiers });
  await mouse("mouseReleased", x1, y1, { modifiers });
  await sleep(350);
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(350);
};
const lanes = (s) => s.tracks[0].automation.lanes;
const volumeLane = (s) => lanes(s).find((l) => l.key === s.tracks[0].automation.volume);
const unity = Math.exp(-6 / 20); // 0 dB on Tracktion's fader law

// Geometry of a lane (AutomationLane.tsx): the timeline's zoom (measured below: an earlier suite
// may have zoomed out, as selection-test does on a narrow window), values between 7 px insets.
let PPS = 64;
const at = (b, t, unit) => ({ x: b.left + t * PPS, y: b.top + 7 + (1 - unit) * (63 - 14) });

// A sustained chord on an instrument track.
await app.send({ type: "project.new", discardChanges: true });
const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 4 });
await app.send({ type: "clip.setNotes", id: c.id, notes: [60, 64, 67].map((pitch) => ({ pitch, start: 0, length: 8, velocity: 110 })) });
// This song's clip by id: right after project.new the previous song's clip can still be drawn.
const clipBox = () => waitBox(`document.querySelector('.clip[data-clip-id="${c.id}"]')`);
PPS = (await clipBox()).width / 4; // the clip is 4 s long
// Clicks snap to the finest grid step at least 14 px wide (time.ts snapStep): zoomed out as far
// as selection-test leaves it, that's a whole bar and 0.5 s lands on 0. Zoom in until beats
// (0.5 s) snap, keeping the 4 s the checks use inside the window.
for (let i = 0; i < 30 && PPS < 40; i++) {
  const b = await clipBox();
  await app.call("Input.dispatchMouseEvent", { type: "mouseWheel", x: b.left + 20, y: b.top + b.height / 2, deltaX: 0, deltaY: -300, modifiers: 2 });
  await sleep(150);
  PPS = (await clipBox()).width / 4;
}
if (PPS < 40) throw new Error(`Couldn't zoom in far enough for beats to snap (${PPS.toFixed(1)} px/s).`);

// A opens a Volume lane (no automation yet: the dashed line at the fader's value).
await app.evaluate(`document.activeElement?.blur()`);
await key("a", "KeyA", 65);
let s = await state();
check("A opens a Volume lane under the track", lanes(s).length === 1 && lanes(s)[0].shown && lanes(s)[0].key === s.tracks[0].automation.volume);
let lane = await waitBox(`document.querySelector(".automation-lane")`);
check("…drawn under the track, with its header beside it", lane !== null && (await box(`document.querySelector(".automation-header")`)) !== null);
check("the track header's automation button is on", (await app.evaluate(`document.querySelector(".toggle-automation").getAttribute("aria-pressed")`)) === "true");

// Click adds points (snapped to the grid: 0.5 s is a beat at 120 bpm).
let p = at(lane, 0.5, 0.2);
await click(p.x, p.y);
p = at(lane, 2.0, 0.9);
await click(p.x, p.y);
s = await state();
let points = volumeLane(s).points;
check("clicking the lane adds points where clicked", points.length === 6 && Math.abs(points[0] - 0.5) < 0.01 && Math.abs(points[3] - 2) < 0.01, JSON.stringify(points));
check("…at the value under the pointer", Math.abs(points[1] - 0.2) < 0.05 && Math.abs(points[4] - 0.9) < 0.05, JSON.stringify(points));
check("…one undo step each", s.undoName === "Add Automation Point", s.undoName);

// Drag the second point down: moved, one undo step; undo puts it back.
p = at(lane, 2.0, points[4]);
let target = at(lane, 3.0, 0.5);
await drag(p.x, p.y, target.x, target.y);
s = await state();
const moved = volumeLane(s).points;
check("dragging a point moves it in time and value", Math.abs(moved[3] - 3) < 0.01 && Math.abs(moved[4] - 0.5) < 0.05, JSON.stringify(moved));
check("…as one undo step", s.undoName === "Move Automation Point", s.undoName);
await key("z", "KeyZ", 90, 2);
s = await state();
check("Ctrl+Z puts the point back", JSON.stringify(volumeLane(s).points) === JSON.stringify(points), JSON.stringify(volumeLane(s).points));

// Shift-drag the line between them: it bends.
const mid = at(lane, 1.25, 0.55);
await drag(mid.x, mid.y, mid.x, mid.y - 30, 8);
s = await state();
check("Shift-dragging a line bends it", volumeLane(s).points[2] !== 0 && s.undoName === "Bend Automation", JSON.stringify(volumeLane(s).points));

// Double-click the first point: deleted. Undo brings it back.
p = at(lane, 0.5, points[1]);
await mouse("mousePressed", p.x, p.y);
await mouse("mouseReleased", p.x, p.y);
await mouse("mousePressed", p.x, p.y, { clickCount: 2 });
await mouse("mouseReleased", p.x, p.y, { clickCount: 2 });
await sleep(400);
s = await state();
check("double-clicking a point deletes it", volumeLane(s).points.length === 3, JSON.stringify(volumeLane(s).points));
await key("z", "KeyZ", 90, 2);
s = await state();
check("…and undo brings it back", volumeLane(s).points.length === 6);

// The lane's menu switches it to Pan, in the same place; the volume curve stays (lane closed).
await clickBox(await waitBox(`document.querySelector(".automation-param")`));
await clickBox(await waitBox(`[...document.querySelectorAll("[role^=menuitem]")].find(e => e.textContent.startsWith("Pan"))`));
s = await state();
const shown = lanes(s).filter((l) => l.shown);
check("the lane's menu switches it to Pan", shown.length === 1 && shown[0].key === s.tracks[0].automation.pan, JSON.stringify(shown.map((l) => l.name)));
check("…and the volume curve is kept", volumeLane(s)?.points.length === 6);

// + opens another lane (the one with a curve first: Volume).
await clickBox(await waitBox(`document.querySelector(".automation-header [aria-label^='Add another automation lane']")`));
s = await state();
check("+ opens another lane, the volume one with its curve", lanes(s).filter((l) => l.shown).map((l) => l.name).join() === "Pan,Volume");
lane = await waitBox(`document.querySelectorAll(".automation-lane")[1]`);

// A curve shapes what is heard: silent first second, full volume from 2 s.
await app.send({ type: "automation.setPoints", key: s.tracks[0].automation.volume, points: [1, 0, 0, 2, unity, 0], action: "Fade In" });
const energy = (file, from, to) => {
  const buf = fs.readFileSync(file);
  const data = buf.indexOf("data") + 8;
  let sum = 0;
  for (let i = data + Math.floor(from * 48000) * 8; i < data + Math.floor(to * 48000) * 8 && i + 4 <= buf.length; i += 4) sum += buf.readFloatLE(i) ** 2;
  return sum;
};
const out = path.join(scratch, "automation.wav");
fs.rmSync(out, { force: true });
const exported = await app.send({ type: "project.export", format: "wav", bitDepth: 32, sampleRate: 48000, path: out });
const quiet = exported.ok ? energy(out, 0.1, 0.9) : -1;
const loud = exported.ok ? energy(out, 2.2, 3.0) : -1;
check("the export follows the curve (silent, then full)", exported.ok && quiet < loud * 0.001 && loud > 0, `quiet ${quiet.toExponential(2)} loud ${loud.toExponential(2)}`);

// Faders follow the curve while playing. (X toggles the mixer: open it only if it isn't.)
for (let i = 0; i < 3 && (await box(`document.querySelector(".mixer")`)) === null; i++) {
  await key("x", "KeyX", 88);
  await waitBox(`document.querySelector(".mixer")`);
}
await waitBox(`document.querySelector(".mixer .fader")`);
await sleep(600); // the mixer slides in; read and drag once it has settled
await playFromStart();
await playedTo(0.4);
const early = Number(await app.evaluate(`document.querySelector(".strip:not(.strip-master) .fader").value`));
await playedTo(2.4);
const late = Number(await app.evaluate(`document.querySelector(".strip:not(.strip-master) .fader").value`));
await app.send({ type: "transport.stop" });
check("the mixer fader follows the volume curve while playing", early < -55 && Math.abs(late) < 1, `${early} → ${late}`);

// Playing a saved song doesn't make it unsaved.
const song = path.join(scratch, "Automation.label");
fs.rmSync(song, { recursive: true, force: true });
check("Save As", (await app.send({ type: "project.saveAs", path: song })).ok);
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "transport.play" });
await sleep(300);
// A refresh while the curve plays (copying a clip refreshes what can be pasted) describes the
// played track once; the curve's own moves don't set off more (they refreshed ~10 times a second).
await app.send({ type: "clip.copy", ids: [c.id] });
await sleep(200);
const refreshesBefore = (await app.send({ type: "audio.stats" })).refresh?.count;
await sleep(2000);
const refreshesWhilePlaying = (await app.send({ type: "audio.stats" })).refresh?.count - refreshesBefore;
await app.send({ type: "transport.stop" });
await sleep(800);
check("a refresh while playing automation doesn't set off more", refreshesWhilePlaying <= 2, `${refreshesWhilePlaying} refreshes in 2 s`);
s = await state();
check("playing automation leaves the song saved", s.dirty === false);

// Touch mode, from the lane header: moving the mixer fader while playing writes it into the curve.
await app.send({ type: "automation.setPoints", key: s.tracks[0].automation.volume, points: [], action: "Clear" });
await app.evaluate(`(() => { const sel = document.querySelector(".automation-mode select"); const set = Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, "value").set; set.call(sel, "touch"); sel.dispatchEvent(new Event("change", { bubbles: true })); })()`);
await waitFor(async () => (await state()).tracks[0].automation.mode === "touch");
s = await state();
check("the lane header's mode menu sets Touch", s.tracks[0].automation.mode === "touch");
const fader = await waitBox(`document.querySelector(".strip:not(.strip-master) .fader")`);
await playFromStart();
await playedTo(0.5);
const fx = fader.left + fader.width / 2;
await mouse("mousePressed", fx, fader.top + fader.height * 0.3);
for (let i = 1; i <= 10; i++) {
  await mouse("mouseMoved", fx, fader.top + fader.height * (0.3 + i * 0.04));
  await sleep(80);
}
await mouse("mouseReleased", fx, fader.top + fader.height * 0.7);
await sleep(600);
await app.send({ type: "transport.stop" });
await waitFor(async () => volumeLane(await state())?.points.length >= 6);
s = await state();
const written = volumeLane(s)?.points ?? [];
check("Touch: the fader moved while playing is written into the curve", written.length >= 6, `${written.length / 3} points`);
check("…starting where it was grabbed (not at the song's start)", written[0] > 0.3, `first at ${written[0]?.toFixed(2)} s`);
check("…and the track stays in Touch", s.tracks[0].automation.mode === "touch");

// Save and reopen: lanes, curve and mode come back.
check("Save", (await app.send({ type: "project.save" })).ok);
await app.send({ type: "project.new", discardChanges: true });
check("reopen", (await app.send({ type: "project.open", path: song, discardChanges: true })).ok);
s = await state();
check("the lanes, the curve and the mode survive save and reopen",
  s.tracks[0].automation.mode === "touch" && lanes(s).filter((l) => l.shown).map((l) => l.name).join() === "Pan,Volume" &&
    JSON.stringify(volumeLane(s).points.map((v) => +v.toFixed(4))) === JSON.stringify(written.map((v) => +v.toFixed(4))));
check("the reopened song is not marked unsaved", s.dirty === false);

// A closes every lane; the button shows the track still has curves.
await app.evaluate(`document.activeElement?.blur()`);
await key("a", "KeyA", 65);
s = await state();
check("A closes the lanes", lanes(s).every((l) => !l.shown) && (await box(`document.querySelector(".automation-lane")`)) === null);
check("…and the automation button says the track has curves", (await app.evaluate(`document.querySelector(".toggle-automation").dataset.hasCurves`)) === "true");

// The master: a fade-out drawn on its Volume lane (opened from the mixer's master strip).
await app.send({ type: "project.new", discardChanges: true });
const m = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const mc = await app.send({ type: "clip.addMidi", trackId: m.id, start: 0, length: 4 });
await app.send({ type: "clip.setNotes", id: mc.id, notes: [60, 64, 67].map((pitch) => ({ pitch, start: 0, length: 8, velocity: 110 })) });
for (let i = 0; i < 3 && (await box(`document.querySelector(".mixer")`)) === null; i++) {
  await key("x", "KeyX", 88);
  await waitBox(`document.querySelector(".mixer")`);
}
await sleep(600);
const masterToggle = await waitBox(`document.querySelector(".strip-master .toggle-automation")`);
await mouse("mousePressed", masterToggle.left + masterToggle.width / 2, masterToggle.top + masterToggle.height / 2);
await mouse("mouseReleased", masterToggle.left + masterToggle.width / 2, masterToggle.top + masterToggle.height / 2);
await sleep(400);
s = await state();
const masterVolume = s.master.automation.volume;
check("the master strip's button opens the master's Volume lane under the tracks",
  s.master.automation.lanes.some((l) => l.key === masterVolume && l.shown) && (await box(`document.querySelector(".master-rows .automation-lane")`)) !== null);
const masterLane = await waitBox(`document.querySelector(".master-rows .automation-lane")`);
p = at(masterLane, 2.0, unity);
await click(p.x, p.y);
p = at(masterLane, 4.0, 0);
await click(p.x, p.y);
s = await state();
const masterPoints = s.master.automation.lanes.find((l) => l.key === masterVolume)?.points ?? [];
check("clicking the master lane draws a fade-out", masterPoints.length === 6 && masterPoints[1] > 0.4 && masterPoints[4] < 0.05, JSON.stringify(masterPoints));
const fadeOut = path.join(scratch, "master-fade.wav");
fs.rmSync(fadeOut, { force: true });
const fe = await app.send({ type: "project.export", format: "wav", bitDepth: 32, sampleRate: 48000, path: fadeOut });
const early2 = fe.ok ? energy(fadeOut, 0.5, 1.5) : -1;
const late2 = fe.ok ? energy(fadeOut, 3.7, 3.95) : -1;
check("the export fades out with the master curve", fe.ok && late2 < early2 * 0.05, `${early2.toExponential(2)} → ${late2.toExponential(2)}`);
const masterSong = path.join(scratch, "Master fade.label");
fs.rmSync(masterSong, { recursive: true, force: true });
await app.send({ type: "project.saveAs", path: masterSong });
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "transport.play" });
await sleep(1500);
await app.send({ type: "transport.stop" });
await sleep(600);
check("playing the master's fade leaves the song saved", (await state()).dirty === false);
await app.send({ type: "project.open", path: masterSong, discardChanges: true });
s = await state();
check("the master's lane and curve come back when the song opens",
  s.master.automation.lanes.some((l) => l.shown && l.points.length === 6));

// An effect's curve playing: Tracktion writes each value it plays into the effect's settings, which
// sends no refresh of its own. A refresh while it plays (copying a clip refreshes what can be
// pasted) describes the track once; the curve's writes don't set off more (they refreshed about
// ten times a second until the transport stopped).
{
  s = await state();
  const trackId = s.tracks[0].id;
  await app.send({ type: "plugin.add", target: trackId, effect: "eq" });
  s = await state();
  const eq = s.tracks[0].plugins.find((p) => p.type !== "4osc" && !p.instrument);
  const param = eq?.params?.[0];
  const curve = await app.send({ type: "automation.setPoints", key: `${eq?.id}/${param?.id}`,
    points: [0, param?.min ?? 0, 0, 4, param?.max ?? 1, 0] });
  check("an effect's parameter gets a curve", curve.ok && !!param, JSON.stringify({ effect: eq?.type, param: param?.id }));
  const clipId = s.tracks[0].clips[0]?.id;
  await app.send({ type: "transport.seek", time: 0 });
  await app.send({ type: "transport.play" });
  await sleep(300);
  await app.send({ type: "clip.copy", ids: [clipId] });
  await sleep(300);
  const before = (await app.send({ type: "audio.stats" })).refresh?.count;
  await sleep(2000);
  const during = (await app.send({ type: "audio.stats" })).refresh?.count - before;
  await app.send({ type: "transport.stop" });
  check("a refresh while an effect's curve plays doesn't set off more", during <= 2, `${during} refreshes in 2 s`);
}

if ((await box(`document.querySelector(".mixer")`)) !== null) await key("x", "KeyX", 88);
await app.send({ type: "project.new", discardChanges: true });
app.close();
