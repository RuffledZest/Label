import { fileURLToPath } from "node:url";
// The song's end marker, looping, the metronome and the time signature, and the start panel of
// an empty song: drag the End flag (snaps to the grid), past-the-end dimming, double-click back
// to automatic, L / K shortcuts, play loops or stops at the end, save and reopen, undo.
// Usage: node song-end-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const mouse = (type, x, y, buttons, modifiers = 0, clickCount = 1) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount, modifiers });
async function drag(x1, y1, x2, y2) {
  await mouse("mousePressed", x1, y1, 1);
  for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 8, y1 + ((y2 - y1) * i) / 8, 1);
  await mouse("mouseReleased", x2, y2, 0);
  await sleep(400);
}
const key = async (k, code, vk) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk });
  await sleep(350);
};
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const clock = () => app.evaluate("document.querySelector('.position-clock').textContent").then((t) => {
  const [m, s] = t.split(":");
  return Number(m) * 60 + Number(s);
});
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 100) {
    if (await fn()) return true;
    await sleep(100);
  }
  return false;
};

// ---- An empty song shows how to start ---------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
await waitFor(() => app.evaluate("!!document.querySelector('.empty-song')"));
check("an empty song shows the start panel", await app.evaluate("!!document.querySelector('.empty-song')"));
let s = await state();
check("an empty song ends after four bars (automatic)", Math.abs(s.end - 8) < 1e-6 && s.endAuto, `end ${s.end}`);
check("new songs loop, metronome off", s.loop === true && s.metronome === false);
const chip = await app.evaluate(`(() => { const b = [...document.querySelectorAll('.empty-song .start-tile[data-kind=instrument]')][0]; const r = b.getBoundingClientRect(); return JSON.stringify({ x: r.left + r.width / 2, y: r.top + r.height / 2, text: b.textContent }); })()`).then(JSON.parse);
await mouse("mousePressed", chip.x, chip.y, 1);
await mouse("mouseReleased", chip.x, chip.y, 0);
await waitFor(async () => (await state()).tracks.length === 1);
s = await state();
check("an instrument's tile adds that instrument track", s.tracks.length === 1 && s.tracks[0].kind === "instrument", chip.text);
check("the start panel goes away once there is a track", !(await app.evaluate("!!document.querySelector('.empty-song')")));

// ---- ...and the songs to carry on with ------------------------------------------------
const kept = path.join(scratch, "Start screen song.label");
fs.rmSync(kept, { recursive: true, force: true });
await app.send({ type: "project.saveAs", path: kept });
await app.send({ type: "project.new", discardChanges: true });
const recentSong = `[...document.querySelectorAll(".recent-song")].find((b) => b.querySelector(".recent-song-name").textContent === "Start screen song")`;
check("a saved song is on the start screen", await waitFor(() => app.evaluate(`!!${recentSong}`)));
await shot(app, "start-screen");
await app.evaluate(`${recentSong}.click(); true`);
check("a click opens it", await waitFor(async () => (await state()).tracks.length === 1));

// ---- The automatic end follows the song ----------------------------------------
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Drums.wav")], start: 0 });
s = await state();
check("the automatic end is 4 s after the last clip", Math.abs(s.end - (s.length + 4)) < 1e-3 && s.endAuto, `end ${s.end}, length ${s.length}`);

// ---- Drag the End flag ------------------------------------------------------------
const flag = await rectOf(".end-marker-flag");
const clip = s.tracks[1].clips[0];
const clipRect = await rectOf(`[data-clip-id="${clip.id}"]`);
const pps = clipRect.width / clip.length;
const bar = (60 / s.bpm) * s.timeSignature[0];
const target = 2 * bar; // end of bar 2
const fromX = flag.left + flag.width / 2;
await drag(fromX, flag.top + flag.height / 2, fromX + (target - s.end) * pps + 3, flag.top + flag.height / 2);
s = await state();
check("dragging the End flag places the end, snapped to the grid", Math.abs(s.end - target) < 1e-3 && !s.endAuto, `end ${s.end}, want ${target}`);
check("the drag is one undo step", s.undoName === "Move Song End", s.undoName);
const shade = await rectOf(".past-end");
const rulerBox = await rectOf(".ruler");
check("everything past the end is dimmed", shade && Math.abs(shade.left - (rulerBox.left + target * pps)) < 3, `shade at ${shade?.left}, end at ${rulerBox.left + target * pps}`);

// A click on the flag (no drag) moves the playhead, like anywhere else in the ruler.
const flagNow = await rectOf(".end-marker-flag");
await mouse("mousePressed", flagNow.left + flagNow.width / 2, flagNow.top + 6, 1);
await mouse("mouseReleased", flagNow.left + flagNow.width / 2, flagNow.top + 6, 0);
await sleep(300);
const clicked = await clock();
s = await state();
check("clicking the End flag moves the playhead there and leaves the end alone", clicked > target - 1 && clicked <= target && Math.abs(s.end - target) < 1e-3, `playhead ${clicked}, end ${s.end}`);

// ---- Playback loops at the end, or stops there ----------------------------------------
const ruler = rulerBox;
await mouse("mousePressed", ruler.left + (target - 0.6) * pps, ruler.top + 10, 1);
await mouse("mouseReleased", ruler.left + (target - 0.6) * pps, ruler.top + 10, 0);
await sleep(300);
await key(" ", "Space", 32);
const looped = await waitFor(async () => (await clock()) < 0.5, 3000);
check("with looping on, playback goes back to the start at the end", looped);
await key(" ", "Space", 32);
await key("l", "KeyL", 76);
s = await state();
check("L turns looping off", s.loop === false);
await mouse("mousePressed", ruler.left + (target - 0.6) * pps, ruler.top + 10, 1);
await mouse("mouseReleased", ruler.left + (target - 0.6) * pps, ruler.top + 10, 0);
await sleep(300);
// What the engine reported while this plays (printed if it doesn't stop): [ms, playing, position].
await app.evaluate(`window.__endTicks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__endTicks.push([Math.round(performance.now()), t.playing, Math.round(t.position * 1000) / 1000])); true`);
await key(" ", "Space", 32);
// 8 s for 0.5 s of song: an output that stalls (WSL's PulseAudio does, often) takes Label a second
// or two to reopen, and this checks the stop, not the speed.
const stopped = await waitFor(async () => !(await app.evaluate("document.querySelector('.play-button').getAttribute('aria-pressed') === 'true'")), 8000);
check("with looping off, playback stops at the end", stopped, stopped ? "" :
  `at ${await clock()}; ticks ${await app.evaluate(`JSON.stringify(window.__endTicks.filter((t, i, a) => i % 6 === 0 || i === a.length - 1).map(([ms, p, pos]) => [ms - window.__endTicks[0][0], p, pos]))`)}`);

// ---- Metronome and time signature -------------------------------------------------------
await key("k", "KeyK", 75);
s = await state();
check("K turns the metronome on", s.metronome === true);
await app.send({ type: "timeSignature.set", numerator: 3, denominator: 4 });
s = await state();
check("the time signature can be set", s.timeSignature[0] === 3 && s.timeSignature[1] === 4);
check("an impossible time signature is refused", !(await app.send({ type: "timeSignature.set", numerator: 3, denominator: 5 })).ok);

// ---- Saved with the song ----------------------------------------------------------------
const songPath = path.join(scratch, "song-end.label");
fs.rmSync(songPath, { recursive: true, force: true });
await app.send({ type: "project.saveAs", path: songPath });
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.open", path: songPath });
s = await state();
check("end, loop, metronome and time signature come back after reopening",
  Math.abs(s.end - target) < 1e-3 && !s.endAuto && s.loop === false && s.metronome === true && s.timeSignature[0] === 3,
  JSON.stringify({ end: s.end, auto: s.endAuto, loop: s.loop, metronome: s.metronome, sig: s.timeSignature }));

// ---- Double-click makes it automatic again; undo puts it back ------------------------------
const flag2 = await rectOf(".end-marker-flag");
await mouse("mousePressed", flag2.left + flag2.width / 2, flag2.top + 6, 1, 0, 1);
await mouse("mouseReleased", flag2.left + flag2.width / 2, flag2.top + 6, 0, 0, 1);
await mouse("mousePressed", flag2.left + flag2.width / 2, flag2.top + 6, 1, 0, 2);
await mouse("mouseReleased", flag2.left + flag2.width / 2, flag2.top + 6, 0, 0, 2);
await sleep(400);
s = await state();
check("double-clicking the End flag makes the end automatic again", s.endAuto && Math.abs(s.end - (s.length + 4)) < 1e-3, `end ${s.end}`);
await app.send({ type: "edit.undo" });
s = await state();
check("undo puts the placed end back", !s.endAuto && Math.abs(s.end - target) < 1e-3, `end ${s.end}`);

// ---- Export stops at a placed end -----------------------------------------------------------
const wav = path.join(scratch, "song-end.wav");
await app.send({ type: "project.export", format: "wav", bitDepth: 16, sampleRate: 48000, path: wav });
const size = fs.statSync(wav).size;
const seconds = (size - 44) / (48000 * 2 * 2);
check("an export stops at the placed end", Math.abs(seconds - target) < 0.05, `${seconds.toFixed(3)} s, end ${target.toFixed(3)} s`);

if (app.logs.some((l) => l.startsWith("EXCEPTION") || l.startsWith("error"))) console.log("FAIL  console errors:\n" + app.logs.join("\n"));
app.close();
