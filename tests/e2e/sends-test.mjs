import { fileURLToPath } from "node:url";
// Buses and sends: + Send → New Reverb Bus from a mixer strip, the bus lane in the arrange view,
// send level drag (one undo step), deleting a bus takes its sends (one undo brings both back),
// the bus is heard in an export, and everything survives save/reopen.
// Usage: node sends-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const click = async (b) => {
  for (const type of ["mousePressed", "mouseReleased"])
    await app.call("Input.dispatchMouseEvent", { type, x: b.left + b.width / 2, y: b.top + b.height / 2, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount: 1 });
  await sleep(350);
};
const waitBox = async (js) => {
  for (let i = 0; i < 50; i++) {
    const b = await box(js);
    if (b) return b;
    await sleep(100);
  }
  return null;
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(350);
};
const exportEnergy = async (name) => {
  // Sum of squares from 1 s to 2 s: the notes have ended, the reverb is still ringing.
  const out = path.join(scratch, name);
  fs.rmSync(out, { force: true });
  const r = await app.send({ type: "project.export", format: "wav", bitDepth: 32, sampleRate: 48000, path: out });
  if (!r.ok) return -1;
  const buf = fs.readFileSync(out);
  const data = buf.indexOf("data") + 8;
  let sum = 0;
  for (let i = data + 48000 * 8; i < data + 2 * 48000 * 8 && i + 4 <= buf.length; i += 4) sum += buf.readFloatLE(i) ** 2;
  return sum;
};

// A short chord on an instrument track.
await app.send({ type: "project.new", discardChanges: true });
const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 2 });
await app.send({ type: "clip.setNotes", id: c.id, notes: [60, 64, 67].map((pitch) => ({ pitch, start: 0, length: 2, velocity: 110 })) });

// Open the mixer (a freshly started page may miss the first key press).
for (let i = 0; i < 3 && (await box(`document.querySelector(".mixer")`)) === null; i++) {
  await key("x", "KeyX", 88);
  await waitBox(`document.querySelector(".mixer")`);
}
await sleep(600); // the mixer slides in; click once it has settled

// + Send → New Reverb Bus.
await click(await waitBox(`document.querySelector(".strip:not(.strip-master) .sends .insert-add")`));
await click(await waitBox(`[...document.querySelectorAll("[role=menuitem]")].find(e => e.textContent === "New Reverb Bus")`));
let s = await state();
const bus = s.tracks.find((x) => x.kind === "bus");
const sendState = s.tracks[0].sends[0];
check("+ Send → New Reverb Bus creates a bus with a reverb", bus && bus.plugins[0]?.name === "Reverb", JSON.stringify(bus?.plugins.map((p) => p.name)));
check("…and a send from the track to it at -6 dB", sendState && sendState.busId === bus?.id && Math.abs(sendState.levelDb + 6) < 0.1, JSON.stringify(sendState));
check("the bus strip shows no sends of its own", (await box(`document.querySelector(".strip[data-kind=bus] .sends-bus")`)) !== null);
check("the arrange view shows the bus lane", (await box(`document.querySelector(".lane[data-kind=bus] .lane-note")`)) !== null);
check("a bus can't take clips", !(await app.send({ type: "clip.addMidi", trackId: bus.id, start: 0, length: 1 })).ok);

// Undo: one step removes both the send and the new bus.
await key("z", "KeyZ", 90, 2);
s = await state();
check("one Ctrl+Z removes the send and the new bus", !s.tracks.some((x) => x.kind === "bus") && s.tracks[0].sends.length === 0);
await key("y", "KeyY", 89, 2);
s = await state();
check("redo brings them back", s.tracks.some((x) => x.kind === "bus") && s.tracks[0].sends.length === 1);

// Drag the send level: changes it, one undo step.
const slider = await box(`document.querySelector(".send-level")`);
const y = slider.top + slider.height / 2;
await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x: slider.left + slider.width * 0.5, y, button: "left", buttons: 1, clickCount: 1 });
for (let i = 1; i <= 5; i++)
  await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x: slider.left + slider.width * (0.5 + (0.45 * i) / 5), y, button: "left", buttons: 1 });
await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x: slider.left + slider.width * 0.95, y, button: "left", buttons: 0, clickCount: 1 });
await sleep(400);
s = await state();
const dragged = s.tracks[0].sends[0].levelDb;
check("dragging the send level changes it", Math.abs(dragged + 6) > 1, `${dragged.toFixed(1)} dB`);
await key("z", "KeyZ", 90, 2);
s = await state();
check("one Ctrl+Z undoes the whole send drag", Math.abs(s.tracks[0].sends[0].levelDb + 6) < 0.1, `${s.tracks[0].sends[0].levelDb.toFixed(1)}`);

// The bus is heard: a reverb tail after the notes, gone when the send is removed.
const wet = await exportEnergy("sends-wet.wav");
const sendId = s.tracks[0].sends[0].id;
await app.send({ type: "send.remove", id: sendId });
const dry = await exportEnergy("sends-dry.wav");
check("the reverb bus is heard in an export (tail after the notes)", wet > dry * 2 && wet > 0, `wet ${wet.toFixed(4)} dry ${dry.toFixed(4)}`);
await app.send({ type: "edit.undo" });
check("after an export, undo still undoes the last edit (remove send)", (await state()).tracks[0].sends.length === 1);

// Deleting the bus takes its sends; one undo brings both back.
const busId = (await state()).tracks.find((x) => x.kind === "bus").id;
await app.send({ type: "track.delete", id: busId });
s = await state();
check("deleting a bus removes the sends to it", s.tracks.length === 1 && s.tracks[0].sends.length === 0);
await app.send({ type: "edit.undo" });
s = await state();
check("one undo brings back the bus and the send", s.tracks.length === 2 && s.tracks[0].sends.length === 1 && s.tracks[0].sends[0].busId === busId);

// Save and reopen.
const bundle = path.join(scratch, "Sends Test.label");
fs.rmSync(bundle, { recursive: true, force: true });
check("save", (await app.send({ type: "project.saveAs", path: bundle })).ok);
await app.send({ type: "project.new", discardChanges: true });
check("reopen", (await app.send({ type: "project.open", path: bundle })).ok);
s = await state();
const reBus = s.tracks.find((x) => x.kind === "bus");
check("bus, its reverb and the send come back", reBus && reBus.plugins[0]?.name === "Reverb" && s.tracks[0].sends[0]?.busId === reBus.id && Math.abs(s.tracks[0].sends[0].levelDb + 6) < 0.1);

await key("x", "KeyX", 88);
await app.send({ type: "project.new", discardChanges: true });
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
