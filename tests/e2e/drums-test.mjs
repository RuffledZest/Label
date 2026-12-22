// The Drums instrument: added from the + Track menu, a beat in it exports with its drums where the
// notes are, a closed hi-hat stops the open one, and the song reopens as it was.
// Usage: node drums-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "drums");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};
fs.rmSync(scratch, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });

// From the menu, as a user would.
const clickOn = async (js) => {
  const b = JSON.parse(await app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`));
  if (!b) return;
  for (const type of ["mousePressed", "mouseReleased"])
    await app.call("Input.dispatchMouseEvent", { type, x: b.left + b.width / 2, y: b.top + b.height / 2, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount: 1 });
};
await clickOn(`document.querySelector(".add-track")`);
const item = `[...document.querySelectorAll("[role=menuitem]")].find((e) => e.textContent === "Instrument: Drums")`;
check("+ Track lists the drums", await waitFor(() => app.evaluate(`!!${item}`)));
await clickOn(item);
check("…and adds a track named Drums", await waitFor(async () => (await state()).tracks[0]?.name === "Drums"));
const track = (await state()).tracks[0];
const kit = track?.plugins[0];
check("its instrument is the drum sampler, with Level and Tune", kit?.type === "labelDrums" && kit.instrument && kit.params.map((p) => p.name).join() === "Level,Tune", JSON.stringify(kit?.params));

// Two bars: kick, snare and an open hat a closed one ends, then an open hat left to ring.
const clip = await app.send({ type: "clip.addMidi", trackId: track.id, start: 0, length: 4 });
const hits = [[36, 0], [38, 1], [46, 2], [42, 2.5], [46, 4]];
check("the beat is written", (await app.send({ type: "clip.setNotes", id: clip.id, notes: hits.map(([pitch, start]) => ({ pitch, start, length: 0.1, velocity: 120 })) })).ok);

await app.evaluate(`document.querySelector(".track-header .track-name")?.click()`);
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "d", code: "KeyD", windowsVirtualKeyCode: 68 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "d", code: "KeyD", windowsVirtualKeyCode: 68 });
check("its card shows in the effects panel", await waitFor(() => app.evaluate(`!!document.querySelector('.effect-card[aria-label="Drums"]')`)));
await shot(app, "drums");
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "d", code: "KeyD", windowsVirtualKeyCode: 68 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "d", code: "KeyD", windowsVirtualKeyCode: 68 });

const exported = async (name) => {
  const out = path.join(scratch, name);
  const r = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
  if (!r.ok) return null;
  const buf = fs.readFileSync(out);
  const data = buf.indexOf("data") + 8;
  /** The loudest left sample between two beats (120 bpm: 24000 frames a beat). */
  return (from, to) => {
    let peak = 0;
    for (let i = data + Math.round(from * 24000) * 6; i + 3 <= Math.min(buf.length, data + Math.round(to * 24000) * 6); i += 6)
      peak = Math.max(peak, Math.abs(buf.readIntLE(i, 3) / 8388608));
    return peak;
  };
};
const peak = await exported("beat.wav");
check("the beat exports", !!peak);
if (peak) {
  check("every hit sounds on its beat", hits.every(([, at]) => peak(at, at + 0.05) > 0.1), hits.map(([, at]) => peak(at, at + 0.05).toFixed(2)).join(" "));
  check("a hit rings past its short note", peak(0.2, 0.4) > 0.05, peak(0.2, 0.4).toFixed(3));
  check("the closed hat stops the open one; left alone it rings on", peak(2.9, 3) < 0.01 && peak(4.9, 5) > 0.02, `${peak(2.9, 3).toFixed(4)} ${peak(4.9, 5).toFixed(4)}`);
}

await app.send({ type: "plugin.setParam", id: kit.id, param: "tune", value: -3 });
const song = path.join(scratch, "Drums.label");
check("the song saves", (await app.send({ type: "project.saveAs", path: song })).ok);
await app.send({ type: "project.new", discardChanges: true });
check("…and opens again", (await app.send({ type: "project.open", path: song })).ok);
const again = (await state()).tracks[0]?.plugins[0];
check("with the kit as it was", again?.type === "labelDrums" && Math.abs(again.params.find((p) => p.name === "Tune").value + 3) < 1e-6, JSON.stringify(again?.params));

await app.send({ type: "project.new", discardChanges: true });
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
