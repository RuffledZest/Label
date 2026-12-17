// Arranging step 1: audio clips' fades (handles and curves), clip gain (drag, type), Normalize and
// Reverse (the clip's ▾ menu), auto crossfades over overlaps and the anti-click edge fades
// (Settings → Editing). Exports are measured to check what plays, not only what the state says.
// Settings are put back as found.
// Usage: node fades-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "fades");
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
const mouse = (type, x, y, buttons, clickCount = 1) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const click = async (x, y) => { await mouse("mousePressed", x, y, 1); await mouse("mouseReleased", x, y, 0); };
async function drag(x1, y1, x2, y2) {
  await mouse("mouseMoved", x1, y1, 0);
  await mouse("mousePressed", x1, y1, 1);
  for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 8, y1 + ((y2 - y1) * i) / 8, 1);
  await mouse("mouseReleased", x2, y2, 0);
}
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
};
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const near = (a, b, tolerance) => Math.abs(a - b) <= tolerance;

// ---- Test audio --------------------------------------------------------------------------------
function writeWav(file, seconds, fn) {
  const rate = 48000, n = Math.round(seconds * rate);
  const buf = Buffer.alloc(44 + n * 2);
  buf.write("RIFF", 0); buf.writeUInt32LE(36 + n * 2, 4); buf.write("WAVE", 8);
  buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(1, 22);
  buf.writeUInt32LE(rate, 24); buf.writeUInt32LE(rate * 2, 28); buf.writeUInt16LE(2, 32); buf.writeUInt16LE(16, 34);
  buf.write("data", 36); buf.writeUInt32LE(n * 2, 40);
  for (let i = 0; i < n; i++) buf.writeInt16LE(Math.round(Math.max(-1, Math.min(1, fn(i / rate))) * 32767), 44 + i * 2);
  fs.writeFileSync(file, buf);
  return file;
}
const tone = writeWav(path.join(scratch, "Tone.wav"), 4, (t) => 0.5 * Math.sin(2 * Math.PI * 220 * t));
// Loud for the first second, then silent: reversed, the silence comes first.
const half = writeWav(path.join(scratch, "Half.wav"), 2, (t) => (t < 1 ? 0.5 * Math.sin(2 * Math.PI * 220 * t) : 0));

/** Reads a 32-bit float WAV (an export): channel 0's samples and the rate. */
function readFloatWav(file) {
  const b = fs.readFileSync(file);
  let p = 12, rate = 48000, channels = 2;
  while (p + 8 <= b.length) {
    const id = b.toString("ascii", p, p + 4), size = b.readUInt32LE(p + 4);
    if (id === "fmt ") { channels = b.readUInt16LE(p + 10); rate = b.readUInt32LE(p + 12); }
    if (id === "data") {
      const n = Math.floor(size / 4 / channels), out = new Float32Array(n);
      for (let i = 0; i < n; i++) out[i] = b.readFloatLE(p + 8 + i * channels * 4);
      return { samples: out, rate };
    }
    p += 8 + size + (size % 2);
  }
  throw new Error("no data chunk in " + file);
}
const peak = ({ samples, rate }, from, to) => {
  let m = 0;
  for (let i = Math.floor(from * rate); i < Math.min(samples.length, Math.floor(to * rate)); i++) m = Math.max(m, Math.abs(samples[i]));
  return m;
};
let exportNumber = 0;
async function exportSong() {
  const out = path.join(scratch, `export-${++exportNumber}.wav`);
  fs.rmSync(out, { force: true });
  const r = await app.send({ type: "project.export", format: "wav", bitDepth: 32, sampleRate: 48000, path: out });
  if (!r.ok) throw new Error(r.error);
  return readFloatWav(out);
}

const found = await app.send({ type: "editing.settings" });
check("Editing settings answer, with both behaviours on by default or as the user left them", found.ok && typeof found.autoCrossfade === "boolean", JSON.stringify(found));

try {
  await app.send({ type: "editing.set", autoCrossfade: true, edgeFades: true, normalizeDb: -1 });
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  const imported = await app.send({ type: "project.import", paths: [tone], start: 0 });
  const id = imported.clipIds?.[0];
  check("a tone is imported", imported.ok && !!id);
  await waitFor(async () => (await clipOf(id))?.peaks.ready, 8000);

  // ---- Edge fades ------------------------------------------------------------------------------
  let c = await clipOf(id);
  check("a new clip has no fades of its own", c.fadeIn === 0 && c.fadeOut === 0 && c.fadeInCurve === "linear");
  check("…but plays 5 ms anti-click fades at its edges", near(c.playedFadeIn, 0.005, 1e-6) && near(c.playedFadeOut, 0.005, 1e-6),
    `${c.playedFadeIn} / ${c.playedFadeOut}`);
  let audio = await exportSong();
  check("…so the export starts from silence", Math.abs(audio.samples[0]) < 0.01 && peak(audio, 0.01, 0.1) > 0.45, `${audio.samples[0]}`);
  await app.send({ type: "editing.set", edgeFades: false });
  c = await clipOf(id);
  check("edge fades off: nothing at the edges", c.playedFadeIn === 0 && c.playedFadeOut === 0);
  await app.send({ type: "editing.set", edgeFades: true });

  // ---- Fade handle (UI) ------------------------------------------------------------------------
  await sleep(300);
  const clipRect = await rectOf(`.clip[data-clip-id="${id}"]`);
  const pps = clipRect.width / 4;
  await mouse("mouseMoved", clipRect.x + clipRect.width / 2, clipRect.y + clipRect.height / 2, 0);
  await sleep(200);
  const handle = await rectOf(`.clip[data-clip-id="${id}"] .clip-fade-handle[data-edge="in"]`);
  check("hovering the clip shows its fade-in handle", !!handle && handle.width > 0);
  const hx = handle.x + handle.width / 2, hy = handle.y + handle.height / 2;
  await drag(hx, hy, hx + pps * 1.0, hy);
  await waitFor(async () => (await clipOf(id)).fadeIn > 0.5);
  c = await clipOf(id);
  check("dragging the handle inwards makes a 1 s fade-in", near(c.fadeIn, 1.0, 0.06), `${c.fadeIn}`);
  check("…and the clip didn't move", c.start === 0 && c.length === 4, `${c.start} ${c.length}`);
  check("the fade is drawn on the clip", (await app.evaluate(`document.querySelectorAll('.clip[data-clip-id="${id}"] .clip-fade-line').length`)) >= 1);
  await key("z", "KeyZ", 90, 2);
  check("undo takes the fade away", await waitFor(async () => (await clipOf(id)).fadeIn === 0));
  await key("y", "KeyY", 89, 2);
  check("redo brings it back", await waitFor(async () => near((await clipOf(id)).fadeIn, 1.0, 0.06)));

  // ---- Curves, measured ------------------------------------------------------------------------
  await app.send({ type: "clip.setFades", id, fadeIn: 1, fadeInCurve: "convex" });
  audio = await exportSong();
  const halfWay = peak(audio, 0.49, 0.51);
  check("a convex 1 s fade-in is at sin(45°) of full level half way", near(halfWay, 0.5 * Math.SQRT1_2, 0.03), halfWay.toFixed(3));
  await app.send({ type: "clip.setFades", id, fadeInCurve: "linear" });
  audio = await exportSong();
  check("…a linear one at half", near(peak(audio, 0.49, 0.51), 0.25, 0.03), peak(audio, 0.49, 0.51).toFixed(3));
  const bad = await app.send({ type: "clip.setFades", id, fadeInCurve: "wobbly" });
  check("an unknown curve is refused", !bad.ok && /linear, convex, concave or s/.test(bad.error), bad.error);
  const tooLong = await app.send({ type: "clip.setFades", id, fadeIn: 3, fadeOut: 3 });
  check("fades longer than the clip together are shrunk to fit it", tooLong.ok && near(tooLong.fadeIn + tooLong.fadeOut, 4, 1e-3), JSON.stringify(tooLong));
  await app.send({ type: "clip.setFades", id, fadeIn: 0, fadeOut: 0 });

  // ---- Gain: typed, then Normalize from the clip's menu -----------------------------------------
  await mouse("mouseMoved", clipRect.x + clipRect.width / 2, clipRect.y + clipRect.height / 2, 0);
  await sleep(200);
  const badge = await rectOf(`.clip[data-clip-id="${id}"] .clip-gain`);
  check("the clip shows its gain", !!badge && (await app.evaluate(`document.querySelector('.clip[data-clip-id="${id}"] .clip-gain').textContent`)) === "0.0 dB");
  await mouse("mousePressed", badge.x + badge.width / 2, badge.y + badge.height / 2, 1, 1);
  await mouse("mouseReleased", badge.x + badge.width / 2, badge.y + badge.height / 2, 0, 1);
  await mouse("mousePressed", badge.x + badge.width / 2, badge.y + badge.height / 2, 1, 2);
  await mouse("mouseReleased", badge.x + badge.width / 2, badge.y + badge.height / 2, 0, 2);
  await sleep(200);
  const typing = await app.evaluate(`document.activeElement?.classList.contains("clip-gain-input")`);
  check("double-clicking the gain lets you type it", typing === true);
  await app.call("Input.insertText", { text: "-6" });
  await key("Enter", "Enter", 13);
  check("typing -6 sets the clip's gain", await waitFor(async () => (await clipOf(id)).gainDb === -6), `${(await clipOf(id)).gainDb}`);
  audio = await exportSong();
  check("…and the clip plays 6 dB quieter", near(peak(audio, 1, 3), 0.25, 0.01), peak(audio, 1, 3).toFixed(3));

  const menuButton = await rectOf(`.clip[data-clip-id="${id}"] .clip-menu-button`);
  await click(menuButton.x + menuButton.width / 2, menuButton.y + menuButton.height / 2);
  await sleep(200);
  const items = await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role^=menuitem]")].map(b => b.textContent))`).then(JSON.parse);
  check("the clip's menu has the curves, Normalize and Reverse", items.some((t) => t.includes("Fade in: Convex")) && items.some((t) => t.includes("Normalize")) && items.some((t) => t.includes("Reverse")),
    items.join(" | "));
  // Chosen with the mouse, as a user does: afterwards Space plays, not reopens the menu (focus
  // used to go back to the menu's button, which took Space for itself).
  const normalize = await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.includes("Normalize")).getBoundingClientRect())`).then(JSON.parse);
  await click(normalize.x + normalize.width / 2, normalize.y + normalize.height / 2);
  await sleep(200);
  check("a menu item chosen with the mouse leaves no focus on the menu's button",
    (await app.evaluate(`!document.activeElement?.closest(".menu")`)) === true, await app.evaluate(`document.activeElement?.className ?? ""`));
  await key(" ", "Space", 32);
  await sleep(300);
  check("…so Space plays the song instead of opening the menu again",
    (await app.evaluate(`!document.querySelector("[role=menu]") && !!document.querySelector('[aria-label="Stop (Space)"]')`)) === true);
  await key(" ", "Space", 32);
  await sleep(300);
  check("Normalize brings the peak to -1 dB (gain +5.0 for a -6 dB tone)", await waitFor(async () => near((await clipOf(id)).gainDb, 5.0, 0.1)), `${(await clipOf(id)).gainDb}`);
  audio = await exportSong();
  const dbPeak = 20 * Math.log10(peak(audio, 1, 3));
  check("…measured in the export", near(dbPeak, -1, 0.1), dbPeak.toFixed(2));
  await app.send({ type: "clip.setGain", id, gainDb: 0 });

  // ---- Reverse -----------------------------------------------------------------------------------
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  const second = (await app.send({ type: "project.import", paths: [half], start: 0 })).clipIds[0];
  const reversed = await app.send({ type: "clip.reverse", id: second });
  check("Reverse turns the clip around", reversed.ok && reversed.reversed === true && (await clipOf(second)).reversed);
  // Exported straight away: the export waits for the reversed copy of the file (made in the background).
  audio = await exportSong();
  const backwards = peak(audio, 0.05, 0.9) < 0.01 && peak(audio, 1.1, 1.9) > 0.45;
  check("…and an export straight away plays it backwards: the silent second first", backwards, `${peak(audio, 0.05, 0.9).toFixed(3)} then ${peak(audio, 1.1, 1.9).toFixed(3)}`);
  check("the reversed waveform is drawn mirrored", (await app.evaluate(`document.querySelector('.clip[data-clip-id="${second}"]').dataset.reversed`)) === "true");
  await key("z", "KeyZ", 90, 2);
  check("undo plays it forwards again", await waitFor(async () => (await clipOf(second)).reversed === false));

  // ---- Auto crossfade ----------------------------------------------------------------------------
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  const a = (await app.send({ type: "project.import", paths: [tone], start: 0 })).clipIds[0];
  const trackId = (await state()).tracks[0].id;
  const b = (await app.send({ type: "project.import", paths: [tone], trackId, start: 3 })).clipIds?.[0];
  check("a second clip overlaps the first by 1 s on the same track", !!b && (await state()).tracks.length === 1);
  await sleep(300);
  check("they crossfade over the overlap", await waitFor(async () => near((await clipOf(a)).playedFadeOut, 1, 0.01) && near((await clipOf(b)).playedFadeIn, 1, 0.01)),
    `${(await clipOf(a)).playedFadeOut} / ${(await clipOf(b)).playedFadeIn}`);
  audio = await exportSong();
  check("…so the overlap isn't twice as loud", peak(audio, 3.2, 3.8) < 0.6, peak(audio, 3.2, 3.8).toFixed(3));
  await app.send({ type: "editing.set", autoCrossfade: false });
  check("auto crossfade off: both play over the overlap", await waitFor(async () => (await clipOf(a)).playedFadeOut < 0.01));

  // ---- Settings → Editing ------------------------------------------------------------------------
  await key(",", "Comma", 188, 2);
  await sleep(500);
  await app.evaluate(`document.querySelector("#settings-tab-editing")?.click(); true`);
  await sleep(400);
  const boxes = await app.evaluate(`document.querySelectorAll("#settings-panel-editing input[type=checkbox]").length`);
  // Auto crossfade, edge fades, and the offer of an imported file's tempo.
  check("Settings has an Editing tab with its three switches", boxes === 3, `${boxes}`);
  await key("Escape", "Escape", 27);
  await sleep(300);
} finally {
  await app.send({ type: "editing.set", autoCrossfade: found.autoCrossfade, edgeFades: found.edgeFades, normalizeDb: found.normalizeDb });
  const back = await app.send({ type: "editing.settings" });
  check("the Editing settings are put back as found", back.autoCrossfade === found.autoCrossfade && back.edgeFades === found.edgeFades && back.normalizeDb === found.normalizeDb);
  await app.send({ type: "project.new", discardChanges: true });
}

console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
