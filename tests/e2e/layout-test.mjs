// Every editor's bar fits its place with the browser and the assistant open, down to the smallest
// window: nothing is cut off, Close is always there, and what the bar leaves out is in its More menu.
// Usage: node layout-test.mjs   (app running with the DevTools port)
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep, toolbarOverflow, useHook } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (js, ms = 8000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await app.evaluate(js)) return true; await sleep(100); }
  return false;
};
const key = async (k, code, vk) => {
  for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: k, code, windowsVirtualKeyCode: vk });
  await sleep(300);
};
const click = async (js, count = 1) => {
  const b = JSON.parse(await app.evaluate(`JSON.stringify((${js}).getBoundingClientRect())`));
  for (let n = 1; n <= count; n++)
    for (const type of ["mousePressed", "mouseReleased"])
      await app.call("Input.dispatchMouseEvent", { type, x: b.x + Math.min(b.width / 2, 40), y: b.y + b.height / 2, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount: n });
  await sleep(300);
};
const size = (width, height) => app.call("Emulation.setDeviceMetricsOverride", { width, height, deviceScaleFactor: 0, mobile: false }).then(() => sleep(400));

if (useHook) {
  console.log("SKIP  the window's size can only be set through DevTools");
  app.close();
  process.exit(0);
}

await app.send({ type: "project.new", discardChanges: true });
const clipOn = async (track) => {
  const added = await app.send({ type: "track.add", ...track });
  const clip = await app.send({ type: "clip.addMidi", trackId: added.id, start: 0, length: 4 });
  await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 60, start: 0, length: 1, velocity: 100 }] });
  return clip.id;
};
const clips = {
  "piano roll": await clipOn({ kind: "instrument", preset: "keys" }),
  "drum steps": await clipOn({ kind: "instrument", preset: "drums" }),
  "vocal editor": await clipOn({ kind: "vocal" }),
};
const vocal = (await state()).tracks.find((t) => t.kind === "vocal");
await app.send({ type: "vocal.setVoice", trackId: vocal.id, path: path.join(here, ".work", "voice", "Label Test Voice") });
await app.send({ type: "song.setKey", root: 9, scale: "Minor" });
for (let i = 0; i < 6; i++) await app.send({ type: "track.add", kind: "instrument", preset: "bass" });

const browserOpen = await app.evaluate(`!!document.querySelector(".browser")`);
if (!browserOpen) await key("b", "KeyB", 66);
await click(`[...document.querySelectorAll(".transport-bar button")].find((b) => b.textContent.includes("Assistant"))`);
check("the browser and the assistant are open", await waitFor(`!!document.querySelector(".browser") && !!document.querySelector(".assistant")`));

const widths = [1920, 1280, 1100, 960];
for (const [name, id] of Object.entries(clips)) {
  await click(`document.querySelector('[data-clip-id="${id}"]')`, 2);
  check(`the ${name} opens`, await waitFor(`!!document.querySelector(".piano-roll-bar")`));
  const out = await toolbarOverflow(app, ".piano-roll-bar", widths, (w) => shot(app, `${name.replace(" ", "-")}-${w}`));
  check(`the ${name}'s bar fits at every width`, out.length === 0, out.join("; "));
  if (name === "vocal editor") {
    await size(960, 600);
    check("Close is in sight in the smallest window", await app.evaluate(`(() => { const r = document.querySelector('.piano-roll-bar button[aria-label^="Close"]').getBoundingClientRect(); const bar = document.querySelector(".piano-roll").getBoundingClientRect(); return r.width > 0 && r.right <= bar.right; })()`));
    await click(`document.querySelector(".bar-more button")`);
    const items = JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll(".menu-item .menu-label")].map((e) => e.textContent))`));
    check("what doesn't fit is in More", ["Keep in key", "Other notes", "Lyrics…", "Lyric sheet", "Quantize"].every((l) => items.includes(l)), items.join(", "));
    await click(`[...document.querySelectorAll(".menu-item")].find((b) => b.textContent === "Lyrics…")`);
    check("...and works from there", await waitFor(`!!document.querySelector(".pr-lyrics-create")`));
    await key("Escape", "Escape", 27);
    await app.call("Emulation.clearDeviceMetricsOverride");
    await sleep(300);
  }
  await click(`document.querySelector('.piano-roll-bar button[aria-label^="Close"]')`);
  check(`the ${name} closes from its bar`, await waitFor(`!document.querySelector(".piano-roll-bar")`));
}

await key("x", "KeyX", 88);
await waitFor(`!!document.querySelector(".mixer")`);
const mixerOut = await toolbarOverflow(app, ".mixer-bar", widths);
check("the mixer's bar fits at every width", mixerOut.length === 0, mixerOut.join("; "));
await size(960, 600);
await shot(app, "mixer-960x600");
const seen = JSON.parse(await app.evaluate(`(() => {
  const box = document.querySelector(".mixer-strips"), edge = box.getBoundingClientRect();
  const inside = (e) => { const r = e.getBoundingClientRect(); return r.height >= 80 && r.top >= edge.top - 1 && r.bottom <= edge.bottom + 1; };
  const master = document.querySelector(".strip-master").getBoundingClientRect();
  return JSON.stringify({ fader: inside(document.querySelector(".strip .fader")), master: master.right <= edge.right + 1 && master.left >= edge.left });
})()`));
check("the faders are in sight in the smallest window", seen.fader);
check("the master stays in sight beside many tracks", seen.master);
await app.call("Emulation.clearDeviceMetricsOverride");
await key("x", "KeyX", 88);

await click(`[...document.querySelectorAll(".transport-bar button")].find((b) => b.textContent.includes("Assistant"))`);
if (!browserOpen) await key("b", "KeyB", 66);
await app.send({ type: "project.new", discardChanges: true });
app.close();
