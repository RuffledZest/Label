// Quantize Audio: an audio clip's menu puts its hits on the grid with warp markers; several clips
// selected go together; undo is one step. The unit tests (AudioQuantizeTests) measure the audio.
// Usage: node audio-quantize-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "audio-quantize");
fs.mkdirSync(scratch, { recursive: true });
const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const state = async () => (await app.send({ type: "project.state" })).state;
const clips = async () => (await state()).tracks.flatMap((t) => t.clips);
const waitFor = async (fn, ms = 8000) => {
  for (let t = 0; t < ms; t += 50) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};
const rectOf = (expr) => app.evaluate(`JSON.stringify((${expr})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const press = async (x, y, button = "left", modifiers = 0) => {
  await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y });
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button, clickCount: 1, modifiers });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button, clickCount: 1, modifiers });
  await sleep(200);
};
const clipAt = async (id) => {
  const r = await rectOf(`document.querySelector('.clip[data-clip-id="${id}"]')`);
  return [r.x + Math.min(60, r.width / 2), r.y + r.height * 0.6];
};
const item = `[...document.querySelectorAll("[role^=menuitem]")].find((b) => b.textContent.trim() === "Quantize Audio…")`;
const dialog = () => app.evaluate(`document.querySelector("dialog[open]")?.textContent ?? ""`);
const button = (name) => app.evaluate(`(() => { const b = [...document.querySelectorAll("dialog[open] button")].find((b) => b.textContent.trim() === ${JSON.stringify(name)}); b?.click(); return !!b; })()`);
const notice = () => app.evaluate(`document.querySelector(".notice")?.textContent ?? ""`);

/** Clicks at these times in a 4 s file. */
function writeClicks(name, times, gain) {
  const rate = 48000, n = rate * 4;
  const buf = Buffer.alloc(44 + n * 2);
  buf.write("RIFF", 0); buf.writeUInt32LE(36 + n * 2, 4); buf.write("WAVE", 8);
  buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(1, 22);
  buf.writeUInt32LE(rate, 24); buf.writeUInt32LE(rate * 2, 28); buf.writeUInt16LE(2, 32); buf.writeUInt16LE(16, 34);
  buf.write("data", 36); buf.writeUInt32LE(n * 2, 40);
  for (const at of times)
    for (let i = 0; i < 96; i++) buf.writeInt16LE(Math.round(gain * 32767 * Math.sin((2 * Math.PI * 2000 * i) / rate)), 44 + (Math.round(at * rate) + i) * 2);
  const file = path.join(scratch, name);
  fs.writeFileSync(file, buf);
  return file;
}

try {
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  await app.send({ type: "tempo.set", bpm: 120 });
  const loose = [0.53, 0.97, 1.54, 2.02, 2.46, 3.05];
  const files = [writeClicks("Close.wav", [loose[0], loose[2]], 0.9), writeClicks("Overhead.wav", loose.map((t) => t + 0.005), 0.4)];
  await app.send({ type: "project.import", paths: [files[0]], start: 0 });
  await app.send({ type: "project.import", paths: [files[1]], start: 0 });
  await waitFor(async () => (await clips()).length === 2 && (await clips()).every((c) => c.peaks.ready));
  const [close, over] = await clips();
  check("two recordings, unwarped", close?.warp.length === 0 && over?.warp.length === 0);
  await app.evaluate(`document.querySelector(".arrange").scrollLeft = 0`);

  // One clip: right-click, Quantize Audio…
  await press(...(await clipAt(over.id)), "right");
  const at = await rectOf(item);
  check("an audio clip's menu offers Quantize Audio…", !!at);
  await press(at.x + at.width / 2, at.y + at.height / 2);
  check("its dialog names the clip", (await dialog()).includes("Overhead"), await dialog());
  await app.evaluate(`(() => { const s = document.querySelector("dialog[open] select"); s.value = "0"; s.dispatchEvent(new Event("change", { bubbles: true })); })()`);
  await shot(app, "dialog");
  check("Quantize closes it", (await button("Quantize")) && (await waitFor(async () => !(await dialog()))), await dialog());
  const quantized = (await clips()).find((c) => c.id === over.id);
  const beats = quantized.warp.map((m) => m.at / 0.5);
  check("each hit has a marker on a beat", quantized.warp.length === loose.length && beats.every((b) => Math.abs(b - Math.round(b)) < 0.01), JSON.stringify(quantized.warp));
  check("it says how far they moved", /Quantized 6 hits to 1\/4/.test(await notice()), await notice());
  check("the other clip is as it was", (await clips()).find((c) => c.id === close.id).warp.length === 0);

  await app.send({ type: "edit.undo" });
  check("one undo puts it back", (await clips()).find((c) => c.id === over.id).warp.length === 0);

  // Both: the same moves for both.
  await press(...(await clipAt(close.id)));
  await press(...(await clipAt(over.id)), "left", 2);
  await press(...(await clipAt(over.id)), "right");
  const both = await rectOf(item);
  check("the menu of several audio clips offers it too", !!both);
  await press(both.x + both.width / 2, both.y + both.height / 2);
  check("the dialog says they go together", (await dialog()).includes("all 2 clips"), await dialog());
  await button("Quantize");
  await waitFor(async () => !(await dialog()));
  const [a, b] = await clips();
  const apart = a.warp.map((m, i) => Math.max(Math.abs(m.source - b.warp[i]?.source), Math.abs(m.at - b.warp[i]?.at)));
  check("both have the same markers", a.warp.length === loose.length && b.warp.length === loose.length && apart.every((d) => d < 0.0005), JSON.stringify([a.warp, b.warp]));
  await shot(app, "together");
  const again = await app.send({ type: "clip.quantize", ids: [a.id, b.id], step: 1, strength: 1 });
  check("quantizing again finds them in place", again.ok && again.hits === loose.length && !again.changed, JSON.stringify(again));
  await app.send({ type: "edit.undo" });
  check("one undo puts both back", (await clips()).every((c) => c.warp.length === 0));

  await app.send({ type: "clip.reverse", id: close.id });
  const refused = await app.send({ type: "clip.quantize", ids: [close.id, over.id], step: 1, strength: 1 });
  check("a reversed clip is refused, and nothing changes", !refused.ok && /reversed/.test(refused.error) && (await clips()).every((c) => c.warp.length === 0), JSON.stringify(refused));
} catch (e) {
  failed++;
  console.log(`FAIL  ${e?.stack ?? e}`);
} finally {
  await app.send({ type: "project.new", discardChanges: true });
  app.close?.();
}
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
