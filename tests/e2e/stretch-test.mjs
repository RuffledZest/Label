// Time and pitch step 3: stretch and pitch per audio clip. Ctrl+drag a clip's edge stretches it;
// the clip's ▾ menu has Pitch and Speed… (semitones, cents, speed, quality). The unit tests
// (ClipStretchTests) measure where the clicks land and the pitch that comes out; this checks the
// window: the drag, its limits, the badge, the dialog, undo, and a clip that follows the tempo.
// Usage: node stretch-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "stretch");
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
const ALT = 1, CTRL = 2;
const mouse = (type, x, y, buttons, modifiers = 0, clickCount = 1) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, modifiers, clickCount });
const click = async (x, y) => { await mouse("mousePressed", x, y, 1); await mouse("mouseReleased", x, y, 0); };
/** Presses with `modifiers`, moves with `moving` (Alt added mid-drag: no snapping). */
const drag = async (x0, y, x1, modifiers, moving = modifiers) => {
  await mouse("mouseMoved", x0, y, 0, modifiers);
  await mouse("mousePressed", x0, y, 1, modifiers);
  for (let i = 1; i <= 8; i++) {
    await mouse("mouseMoved", x0 + ((x1 - x0) * i) / 8, y, 1, moving);
    await sleep(16);
  }
  await mouse("mouseReleased", x1, y, 0, moving);
  await sleep(300);
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
};
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const badgeOf = (id) => app.evaluate(`document.querySelector('.clip[data-clip-id="${id}"] .clip-tempo')?.textContent ?? null`);
const near = (a, b, tolerance) => Math.abs(a - b) <= tolerance;
/** Undo, then wait until the page draws the clip at its length again (a drag reads its edge). */
const undoAndRedraw = async (id, pps) => {
  await app.send({ type: "edit.undo" });
  const length = (await clipOf(id)).length;
  return waitFor(async () => near((await rectOf(`.clip[data-clip-id="${id}"]`)).width, length * pps, 2));
};

/** Clicks every half second: 2 s, four beats at 120 BPM. */
function writeClicks(file) {
  const rate = 48000, n = rate * 2;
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
  await sleep(200);
  return true;
}

/** Types into the dialog's field labelled `label` (its text replaced). */
async function typeInto(label, text) {
  const ok = await app.evaluate(`(() => {
    const field = [...document.querySelectorAll("dialog[open] .clip-stretch-field")].find((f) => f.querySelector("span")?.textContent === ${JSON.stringify(label)});
    const input = field?.querySelector("input");
    if (!input) return false;
    input.focus();
    input.select();
    return true;
  })()`);
  if (ok) await app.call("Input.insertText", { text });
  return ok;
}

try {
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  await app.send({ type: "tempo.set", bpm: 120 });
  const imported = await app.send({ type: "project.import", paths: [writeClicks(path.join(scratch, "Clicks.wav"))], start: 0 });
  const id = imported.clipIds?.[0];
  let c = await clipOf(id);
  check("a click track is imported at its own speed and pitch", imported.ok && !!c && c.speed === 1 && c.pitch === 0 && c.stretchQuality === "best",
    JSON.stringify(c && { speed: c.speed, pitch: c.pitch, quality: c.stretchQuality }));
  await waitFor(async () => (await clipOf(id))?.peaks.ready, 8000);

  // A zoom where a 1 s clip still shows its tools (wider than 32 px) and 12 s fit in the window: an
  // earlier suite (selection-test) can leave the song zoomed far out.
  const widthNow = async () => (await rectOf(`.clip[data-clip-id="${id}"]`)).width / c.length;
  for (let i = 0; i < 30 && (await widthNow()) < 50; i++) {
    await app.evaluate(`document.querySelector('button[aria-label="Zoom in"]')?.click(); true`);
    await sleep(150);
  }
  for (let i = 0; i < 30 && (await widthNow()) > 80; i++) {
    await app.evaluate(`document.querySelector('button[aria-label="Zoom out"]')?.click(); true`);
    await sleep(150);
  }

  await app.evaluate(`(() => { const a = document.querySelector(".arrange"); if (a) a.scrollLeft = 0; return true; })()`);
  await sleep(200);

  // Ctrl+drag the right edge from 2 s to 4 s (on the grid): half speed.
  let r = await rectOf(`.clip[data-clip-id="${id}"]`);
  const pps = r.width / c.length;
  check("zoomed so the checks fit", pps >= 40 && pps <= 100, `${pps.toFixed(1)} px/s`);
  await drag(r.right - 3, r.top + r.height / 2, r.right - 3 + 2 * pps, CTRL);
  c = await clipOf(id);
  check("Ctrl+dragging the end edge stretches the clip to twice its length, at half speed",
    near(c.length, 4, 0.01) && near(c.speed, 0.5, 0.005) && near(c.start, 0, 1e-6), JSON.stringify({ start: c.start, length: c.length, speed: c.speed }));
  check("…as one undo step", (await state()).undoName === "Stretch Clip", (await state()).undoName);
  check("…and the clip shows its speed", (await badgeOf(id)) === "50%", String(await badgeOf(id)));
  await shot(app, "stretch-half-speed");

  // Past the limit (a quarter of its speed now would be 12.5%): the drag stops at 25%.
  r = await rectOf(`.clip[data-clip-id="${id}"]`);
  await drag(r.right - 3, r.top + r.height / 2, r.right - 3 + 8 * pps, CTRL);
  c = await clipOf(id);
  check("a stretch stops at 25% speed", near(c.speed, 0.25, 0.005) && near(c.length, 8, 0.02), JSON.stringify({ length: c.length, speed: c.speed }));
  await undoAndRedraw(id, pps);

  // A plain drag of the edge still trims (and keeps the speed).
  r = await rectOf(`.clip[data-clip-id="${id}"]`);
  // Alt: no snapping (an earlier suite's zoom can leave the grid at bars, which would snap 3 s to 4).
  await drag(r.right - 3, r.top + r.height / 2, r.right - 3 - 1 * pps, ALT);
  c = await clipOf(id);
  check("an edge drag without Ctrl still trims, keeping the speed", near(c.length, 3, 0.02) && near(c.speed, 0.5, 0.005), JSON.stringify({ length: c.length, speed: c.speed }));
  await undoAndRedraw(id, pps);

  // Pitch and Speed…: up 3 semitones and 50 cents.
  check("the clip's menu has Pitch and Speed…", await choose(id, "Pitch and Speed"));
  check("…which shows its speed", (await app.evaluate(`[...document.querySelectorAll("dialog[open] .clip-stretch-field input")].map((i) => i.value).join(",")`)) === "0,0,50");
  await typeInto("Pitch", "3");
  await typeInto("Fine", "50");
  await key("Enter", "Enter", 13);
  await sleep(300);
  c = await clipOf(id);
  check("typing 3 semitones and 50 cents pitches the clip up 3.5 semitones, at the same length", near(c.pitch, 3.5, 1e-6) && near(c.length, 4, 0.01),
    JSON.stringify({ pitch: c.pitch, length: c.length }));
  check("…and the dialog closes", (await app.evaluate(`!document.querySelector("dialog[open] .clip-stretch-field")`)) === true);
  check("the badge shows speed and pitch", (await badgeOf(id)) === "50% · +3 st 50 c", String(await badgeOf(id)));

  // Speed 200% and Faster quality, in one step.
  const again = await choose(id, "Pitch and Speed");
  await shot(app, "stretch-dialog-again");
  check("Pitch and Speed… opens again", again && (await app.evaluate(`!!document.querySelector("dialog[open] .clip-stretch-field")`)) === true);
  await typeInto("Speed", "200");
  await app.evaluate(`(() => { const s = document.querySelector("dialog[open] .clip-stretch-field select"); s.value = "faster"; s.dispatchEvent(new Event("change", { bubbles: true })); return true; })()`);
  const apply = await rectOf(`dialog[open] .dialog-button-primary`);
  // A real click (a press on a clip's dialog once went to the clip under it, and the button missed its click).
  await click(apply.x + apply.width / 2, apply.y + apply.height / 2);
  await sleep(300);
  c = await clipOf(id);
  check("speed 200% plays the same part of the file in a quarter of the time", near(c.speed, 2, 1e-6) && near(c.length, 1, 0.01) && near(c.pitch, 3.5, 1e-6),
    JSON.stringify({ speed: c.speed, length: c.length, pitch: c.pitch }));
  check("…with Faster quality", c.stretchQuality === "faster", c.stretchQuality);

  // Refused values say why and change nothing.
  await choose(id, "Pitch and Speed");
  await typeInto("Pitch", "30");
  await key("Enter", "Enter", 13);
  await sleep(300);
  const note = await app.evaluate(`document.querySelector("dialog[open] .clip-tempo-note")?.textContent ?? ""`);
  check("a pitch past 24 semitones is refused in the dialog", /between -24 and \+24/.test(note), note);
  check("…and nothing changed", near((await clipOf(id)).pitch, 3.5, 1e-6));
  // Reset: original pitch and speed.
  const reset = await app.evaluate(`JSON.stringify([...document.querySelectorAll("dialog[open] .dialog-button")].find((b) => b.textContent === "Reset").getBoundingClientRect())`).then(JSON.parse);
  await click(reset.x + reset.width / 2, reset.y + reset.height / 2);
  await sleep(300);
  c = await clipOf(id);
  check("Reset puts the original pitch and speed back", c.pitch === 0 && near(c.speed, 1, 1e-6) && near(c.length, 2, 0.01) && !(await badgeOf(id)),
    JSON.stringify({ pitch: c.pitch, speed: c.speed, length: c.length }));
  await app.send({ type: "edit.undo" });
  c = await clipOf(id);
  check("undo brings them back", near(c.pitch, 3.5, 1e-6) && near(c.speed, 2, 1e-6), JSON.stringify({ pitch: c.pitch, speed: c.speed }));

  // Off the grid (Alt added once the stretch has started), then only the pitch changed in the dialog:
  // the exact speed the drag gave stays (the dialog shows it rounded to 0.1%).
  await app.send({ type: "clip.setStretch", id, speed: 1, pitch: 0 });
  await waitFor(async () => near((await rectOf(`.clip[data-clip-id="${id}"]`)).width, 2 * pps, 2));
  r = await rectOf(`.clip[data-clip-id="${id}"]`);
  await drag(r.right - 3, r.top + r.height / 2, r.right - 3 + 1.7 * pps, CTRL, CTRL | ALT);
  const free = await clipOf(id);
  check("adding Alt while stretching leaves the edge off the grid", free.length > 3.55 && free.length < 3.85 && Math.abs(free.length * 2 - Math.round(free.length * 2)) > 0.01,
    JSON.stringify({ length: free.length, speed: free.speed }));
  await choose(id, "Pitch and Speed");
  await typeInto("Pitch", "-2");
  await key("Enter", "Enter", 13);
  await sleep(300);
  c = await clipOf(id);
  check("changing only the pitch keeps a dragged stretch's exact length", c.pitch === -2 && c.length === free.length && c.speed === free.speed,
    JSON.stringify({ pitch: c.pitch, length: c.length, was: free.length }));
  check("…as a Clip Pitch step", (await state()).undoName === "Clip Pitch", (await state()).undoName);

  // Ctrl+click (no drag) on an edge still toggles the clip in and out of the selection.
  const selectedNow = async () => app.evaluate(`document.querySelector('.clip[data-clip-id="${id}"]')?.dataset.selected === "true"`);
  r = await rectOf(`.clip[data-clip-id="${id}"]`);
  await click(r.left + r.width / 2, r.top + r.height / 2);
  const before = await selectedNow();
  await mouse("mouseMoved", r.right - 3, r.top + r.height / 2, 0, CTRL);
  await mouse("mousePressed", r.right - 3, r.top + r.height / 2, 1, CTRL);
  await mouse("mouseReleased", r.right - 3, r.top + r.height / 2, 0, CTRL);
  await sleep(200);
  check("Ctrl+click on a selected clip's edge deselects it (no stretch)", before && !(await selectedNow()) && (await clipOf(id)).length === c.length);

  // A clip that follows the tempo: Ctrl+drag sets its own tempo; its speed field is off.
  await app.send({ type: "clip.setStretch", id, speed: 1, pitch: 0 });
  await app.send({ type: "clip.setFollowTempo", id, on: true });
  await waitFor(async () => near((await rectOf(`.clip[data-clip-id="${id}"]`)).width, 2 * pps, 2));
  r = await rectOf(`.clip[data-clip-id="${id}"]`);
  await drag(r.right - 3, r.top + r.height / 2, r.right - 3 + 2 * pps, CTRL);
  c = await clipOf(id);
  check("stretching a clip that follows the tempo to twice its length doubles its own tempo", c.followTempo && near(c.bpm, 240, 0.5) && near(c.length, 4, 0.01),
    JSON.stringify({ bpm: c.bpm, length: c.length }));
  check("…and its badge shows that tempo", (await badgeOf(id)) === "240 BPM", String(await badgeOf(id)));
  await choose(id, "Pitch and Speed");
  check("its Pitch and Speed… has no speed of its own", (await app.evaluate(`document.querySelectorAll("dialog[open] .clip-stretch-field input")[2].disabled`)) === true);
  await key("Escape", "Escape", 27);
  const refused = await app.send({ type: "clip.setStretch", id, speed: 0.5 });
  check("…and a speed for it is refused, saying why", !refused.ok && /follows the song's tempo/.test(refused.error), refused.error);
} finally {
  await app.send({ type: "project.new", discardChanges: true });
}

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
