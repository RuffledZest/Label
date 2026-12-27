// A MIDI keyboard's knobs move Label's controls (daw/MidiControl): learn from a slider's right-click
// menu, move, undo, cancel, automation, forget, save and open again. The knob is midi.controller.
// Usage: node midi-control-test.mjs   (expects the app already running with the DevTools port)
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 5000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) {
    if (await fn()) return true;
    await sleep(100);
  }
  return false;
};
const near = (a, b, by = 0.05) => Math.abs(a - b) < by;
const knob = (controller, value) => app.send({ type: "midi.controller", controller, value });
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const press = async (x, y, button = "left") => {
  const buttons = button === "right" ? 2 : 1;
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button, buttons, clickCount: 1 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button, buttons: 0, clickCount: 1 });
  await sleep(250);
};
const menuOn = async (sel) => {
  const r = await rectOf(sel);
  if (!r) throw new Error(`Nothing at ${sel}`);
  await press(r.left + r.width / 2, r.top + r.height / 2, "right");
  return JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role=menuitem]")].map((b) => b.textContent))`));
};
const choose = async (text) => {
  const r = JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll("[role=menuitem]")].find((b) => b.textContent.startsWith(${JSON.stringify(text)}))?.getBoundingClientRect() ?? null)`));
  if (!r) throw new Error(`No ${text} in the menu`);
  await press(r.left + 20, r.top + r.height / 2);
};
const escape = async () => {
  for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  await sleep(250);
};
const statusText = () => app.evaluate(`document.querySelector(".midi-learn")?.textContent ?? ""`);
const track = async () => (await state()).tracks[0];

await app.send({ type: "project.new", discardChanges: true });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
await sleep(300);
const openedMixer = !(await rectOf(".mixer"));
if (openedMixer) {
  await app.evaluate(`[...document.querySelectorAll("button")].find((b) => b.textContent === "Mixer").click()`);
  await waitFor(() => rectOf(".mixer"));
}
const fader = '.mixer input.fader[aria-label="Volume for Keys"]';
const pan = '.mixer input[aria-label="Pan for Keys"]';
await waitFor(() => rectOf(fader));

// ---- Learn ---------------------------------------------------------------------------------------------
await knob(21, 5); // moved before asking: not the answer
let items = await menuOn(fader);
check("a fader's right-click menu learns a MIDI control", items.length === 1 && items[0].startsWith("Learn MIDI Control"), items.join(", "));
await choose("Learn MIDI Control");
check("the status bar says what to do, and for which control", /Move a knob.*Volume for Keys/.test(await statusText()), await statusText());
await shot(app, "learning");
const before = (await track()).volumeDb;
await knob(21, 60);
await waitFor(async () => (await state()).midiLearn === "");
let s = await state();
check("the knob moved is the one", s.midiControls.length === 1 && s.midiControls[0].controller === 21 && s.midiControls[0].key === s.tracks[0].automation.volume, JSON.stringify(s.midiControls));
check("...and learning it moves nothing", near((await track()).volumeDb, before));
check("the slider shows it has one", (await app.evaluate(`document.querySelector(${JSON.stringify(fader)}).dataset.midi`)) === "linked");

// ---- Move ----------------------------------------------------------------------------------------------
await knob(21, 100);
await knob(21, 0);
await waitFor(async () => (await track()).volumeDb < -90);
check("turned all the way down, the track is silent", (await track()).volumeDb < -90, String((await track()).volumeDb));
await knob(21, 127);
await waitFor(async () => (await track()).volumeDb > 5);
check("all the way up, the fader is at its top", near((await track()).volumeDb, 6, 0.2), String((await track()).volumeDb));
await app.send({ type: "edit.undo" });
check("one undo takes back the whole turn", near((await track()).volumeDb, before), String((await track()).volumeDb));

// ---- Another, cancelled, then learned from the same knob ---------------------------------------------------
await menuOn(pan);
await choose("Learn MIDI Control");
await escape();
s = await state();
check("Escape stops waiting", s.midiLearn === "" && s.midiControls.length === 1 && (await statusText()) === "" && !!(await rectOf(".mixer")));
await menuOn(pan);
await choose("Learn MIDI Control");
await knob(21, 64);
await waitFor(async () => (await state()).midiControls.length === 2);
await sleep(700);
await knob(21, 127);
await waitFor(async () => (await track()).pan > 0.9);
check("one knob moves two controls", near((await track()).pan, 1) && near((await track()).volumeDb, 6, 0.2), JSON.stringify([(await track()).pan, (await track()).volumeDb]));
await app.send({ type: "edit.undo" });
check("...in one undo step", near((await track()).pan, 0) && near((await track()).volumeDb, before));

// ---- Into automation -------------------------------------------------------------------------------------
await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 16 });
await app.send({ type: "automation.setMode", trackId: keys.id, mode: "touch" });
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "transport.play" });
await sleep(600);
for (let v = 40; v <= 100; v += 10) {
  await knob(21, v);
  await sleep(60);
}
await sleep(1200);
await app.send({ type: "transport.stop" });
const lane = async () => (await track()).automation.lanes.find((l) => l.name === "Volume" && l.points.length > 0);
check("while playing in Touch, a turn is written as automation", await waitFor(async () => !!(await lane())), JSON.stringify((await track()).automation.lanes.map((l) => [l.name, l.points.length])));

// ---- Saved, and forgotten --------------------------------------------------------------------------------
const saved = path.join(scratch, "Knobs.label");
await app.send({ type: "project.saveAs", path: saved });
await app.send({ type: "project.new", discardChanges: true });
check("a new song has none", (await state()).midiControls.length === 0);
await app.send({ type: "project.open", path: saved, discardChanges: true });
await sleep(500);
s = await state();
check("opened again, the song has its links", s.midiControls.length === 2 && s.midiControls.some((c) => c.key === s.tracks[0].automation.pan), JSON.stringify(s.midiControls));
await waitFor(() => rectOf(pan));
items = await menuOn(pan);
check("the menu can forget it", items.includes("Forget CC 21"), items.join(", "));
await choose("Forget CC 21");
check("...and it is forgotten", await waitFor(async () => (await state()).midiControls.length === 1));
const refused = await app.send({ type: "midiControl.learn", key: "nothing/here" });
check("something that isn't there can't learn", !refused.ok, refused.error);

// The notice about the last one learned goes by itself, also while the song keeps changing.
await menuOn(pan);
await choose("Learn MIDI Control");
await knob(22, 10);
const noticed = () => app.evaluate(`document.querySelector(".notice")?.textContent ?? ""`);
check("a notice says what was learned", await waitFor(async () => (await noticed()).includes("CC 22")), await noticed());
for (let i = 0; i < 14; i++) {
  await app.send({ type: "track.setPan", id: (await track()).id, pan: i / 20 });
  await sleep(450);
}
check("...and goes after a few seconds, edits or not", (await noticed()) === "", await noticed());
if (openedMixer) await app.evaluate(`document.querySelector(".mixer .icon-button:not(.help-button)").click(); true`); // as it was

await app.send({ type: "project.new", discardChanges: true });
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
