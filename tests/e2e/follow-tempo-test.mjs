// Time and pitch step 2: an audio clip that follows the song's tempo (the clip's ▾ menu: Follow
// Tempo, Clip Tempo…). The unit tests (FollowTempoTests) measure where its beats land; this checks
// the window: the menu, the badge, the clip's length following a tempo change, the dialog, undo.
// Usage: node follow-tempo-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "follow-tempo");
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
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
};
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const near = (a, b, tolerance) => Math.abs(a - b) <= tolerance;

/** Clicks every `every` seconds: 2 s, four beats at 120 BPM. */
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

try {
  await app.send({ type: "project.new", discardChanges: true });
  await sleep(300);
  await app.send({ type: "tempo.set", bpm: 120 });
  const imported = await app.send({ type: "project.import", paths: [writeClicks(path.join(scratch, "Clicks.wav"))], start: 0 });
  const id = imported.clipIds?.[0];
  check("a click track is imported, playing as recorded", imported.ok && !!id && (await clipOf(id))?.followTempo === false);
  await waitFor(async () => (await clipOf(id))?.peaks.ready, 8000);

  check("the clip's menu has Follow Tempo", await choose(id, "Follow Tempo"));
  let c = await clipOf(id);
  check("…which makes the clip follow, at the song's tempo where it starts", c.followTempo && near(c.bpm, 120, 0.01) && near(c.length, 2, 1e-3),
    JSON.stringify({ followTempo: c.followTempo, bpm: c.bpm, length: c.length }));
  check("…as one undo step", (await state()).undoName === "Follow Tempo", (await state()).undoName);
  const badge = await app.evaluate(`document.querySelector('.clip[data-clip-id="${id}"] .clip-tempo')?.textContent ?? null`);
  check("the clip shows its own tempo", badge === "120 BPM", String(badge));

  await app.send({ type: "tempo.set", bpm: 60 });
  check("at half the tempo the clip is twice as long", await waitFor(async () => near((await clipOf(id)).length, 4, 1e-3)), `${(await clipOf(id)).length}`);
  await shot(app, "follow-tempo-clip");

  // Its buttons take a mouse click (a press on a clip's dialog once went to the clip under it).
  await choose(id, "Clip Tempo");
  const cancel = await app.evaluate(`JSON.stringify([...document.querySelectorAll("dialog[open] .dialog-button")].find((b) => b.textContent === "Cancel")?.getBoundingClientRect() ?? null)`).then(JSON.parse);
  if (cancel) await click(cancel.x + cancel.width / 2, cancel.y + cancel.height / 2);
  await sleep(200);
  check("Clip Tempo…'s Cancel closes it with a click", !!cancel && (await app.evaluate(`!document.querySelector("dialog[open] .clip-tempo-field")`)) === true);

  // Clip Tempo…: the tempo its file was played at.
  check("the clip's menu has Clip Tempo…", await choose(id, "Clip Tempo"));
  check("…which asks for the tempo", (await app.evaluate(`!!document.querySelector("dialog .clip-tempo-field input")`)) === true);
  await app.evaluate(`(() => { const i = document.querySelector("dialog .clip-tempo-field input"); i.focus(); i.select(); return true; })()`);
  await app.call("Input.insertText", { text: "90" });
  await key("Enter", "Enter", 13);
  await sleep(300);
  c = await clipOf(id);
  // The same file, three beats at 90, at 60 BPM: 3 s.
  check("typing 90 sets the clip's own tempo, and it keeps its file's stretch", near(c.bpm, 90, 0.01) && near(c.length, 3, 1e-3),
    JSON.stringify({ bpm: c.bpm, length: c.length }));
  check("…and the dialog closes", (await app.evaluate(`!document.querySelector("dialog .clip-tempo-field")`)) === true);
  const refused = await app.send({ type: "clip.setFollowTempo", id, bpm: 1000 });
  check("a tempo out of range is refused", !refused.ok && /between 30 and 400/.test(refused.error), refused.error);
  // Tracktion would reverse a clip that follows below 60 BPM at the wrong place in its file.
  const slow = await app.send({ type: "clip.setFollowTempo", id, bpm: 40 });
  const reverseSlow = await app.send({ type: "clip.reverse", id });
  check("a clip following below 60 BPM can't be reversed, and says why", slow.ok && !reverseSlow.ok && /below 60 BPM/.test(reverseSlow.error), reverseSlow.error);
  await app.send({ type: "edit.undo" });

  await app.send({ type: "edit.undo" });
  c = await clipOf(id);
  check("undo puts the clip's tempo back", near(c.bpm, 120, 0.01) && near(c.length, 4, 1e-3), JSON.stringify({ bpm: c.bpm, length: c.length }));

  check("choosing Follow Tempo again turns it off", await choose(id, "Follow Tempo"));
  c = await clipOf(id);
  check("…and the clip plays its file as recorded again", !c.followTempo && near(c.length, 2, 1e-3), JSON.stringify({ followTempo: c.followTempo, length: c.length }));
  check("…with no badge", (await app.evaluate(`!document.querySelector('.clip[data-clip-id="${id}"] .clip-tempo')`)) === true);
} finally {
  await app.send({ type: "project.new", discardChanges: true });
}

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
console.log(failed ? `\n${failed} failed` : "\nall passed");
process.exit(failed ? 1 : 0);
