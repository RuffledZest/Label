// MIDI input (daw/MidiInput, transport/MusicalTyping): an instrument track armed from its header
// plays what the MIDI inputs play; musical typing (Ctrl+K) turns the computer's keys into a
// keyboard on that input; recording while typing writes the notes into a MIDI clip named after
// the track, one undo step. The letter shortcuts wait while typing is on and work again after.
// No microphone is opened: only MIDI is armed.
// Usage: node midi-input-test.mjs   (app running with the DevTools port)
import { connect, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const click = async (box) => {
  const x = box.left + box.width / 2, y = box.top + box.height / 2;
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", buttons: 1, clickCount: 1 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button: "left", buttons: 0, clickCount: 1 });
  await sleep(250);
};
const CTRL = 2;
const keyEvent = (type, key, code, vk, modifiers = 0) =>
  app.call("Input.dispatchKeyEvent", { type, key, code, windowsVirtualKeyCode: vk, modifiers });
const press = async (key, code, vk, modifiers = 0) => {
  await keyEvent("keyDown", key, code, vk, modifiers);
  await keyEvent("keyUp", key, code, vk, modifiers);
  await sleep(200);
};
const play = async (key, code, vk, holdMs = 250) => {
  await keyEvent("keyDown", key, code, vk);
  await sleep(holdMs);
  await keyEvent("keyUp", key, code, vk);
  await sleep(150);
};
const waitFor = async (fn, ms = 8000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};
const statusText = () => app.evaluate(`document.querySelector('.musical-typing')?.textContent ?? null`);

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", index: 0, bpm: 120 });
const added = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
check("an instrument track", added.ok);
await sleep(500);

// ---- Arm it from its header --------------------------------------------------------------------
const arm = await rect(`.track-header .toggle-arm`);
check("instrument tracks have an arm button", arm !== null);
if (arm) await click(arm);
check("arming connects the MIDI inputs", await waitFor(async () => (await state()).tracks[0]?.armed === true), JSON.stringify((await state()).tracks[0]?.armed));
const devices = await app.send({ type: "midi.devices" });
check("the MIDI keyboards are listed (maybe none)", devices.ok && Array.isArray(devices.devices), JSON.stringify(devices.devices));

// ---- Musical typing ----------------------------------------------------------------------------
await app.evaluate("document.activeElement?.blur()");
await press("k", "KeyK", 75, CTRL);
check("Ctrl+K turns musical typing on", await waitFor(async () => (await statusText()) !== null), String(await statusText()));
check("it shows the octave and velocity, and that a track is armed", /C4 · velocity 100/.test((await statusText()) ?? "") && !/arm an instrument/.test((await statusText()) ?? ""),
  String(await statusText()));
await press("x", "KeyX", 88);
check("X moves up an octave", /C5/.test((await statusText()) ?? ""), String(await statusText()));
await press("z", "KeyZ", 90);
const loopBefore = (await state()).loop;
await press("l", "KeyL", 76);
check("letter shortcuts wait while it's on (L played a note, didn't toggle the loop)", (await state()).loop === loopBefore);

// ---- Record what's typed -----------------------------------------------------------------------
const rec = await app.send({ type: "transport.record" });
check("recording starts with only MIDI armed (no microphone)", rec.ok && rec.recording, JSON.stringify(rec));
await sleep(600);
await play("a", "KeyA", 65);   // C4
await play("d", "KeyD", 68);   // E4
await play("g", "KeyG", 71);   // G4
await sleep(300);
await app.send({ type: "transport.record" });   // stop
check("the take lands as a MIDI clip on the track", await waitFor(async () => (await state()).tracks[0]?.clips.length === 1, 10000),
  JSON.stringify((await state()).tracks[0]?.clips.map((c) => [c.kind, c.name])));
let s = await state();
const clip = s.tracks[0]?.clips[0];
check("named after its track", clip?.kind === "midi" && clip.name === s.tracks[0].name, `${clip?.kind} ${clip?.name}`);
check("holding the typed notes, in order", JSON.stringify(clip?.notes.map((n) => n.pitch)) === JSON.stringify([60, 64, 67]), JSON.stringify(clip?.notes));
check("at the typed velocity", clip?.notes.every((n) => Math.abs(n.velocity - 100) <= 1), JSON.stringify(clip?.notes.map((n) => n.velocity)));
check("the recording is one undo step", s.undoName === "Record", s.undoName);
await app.send({ type: "edit.undo" });
check("undo takes it back", (await state()).tracks[0]?.clips.length === 0);

// ---- Off again ---------------------------------------------------------------------------------
await press("k", "KeyK", 75, CTRL);
check("Ctrl+K turns it off", await waitFor(async () => (await statusText()) === null));
await press("l", "KeyL", 76);
check("and the letter shortcuts work again (L toggles the loop)", (await state()).loop !== loopBefore);
await press("l", "KeyL", 76);

const header = await rect(`.track-header .toggle-arm`);
if (header) await click(header);
check("disarming lets the inputs go", await waitFor(async () => (await state()).tracks[0]?.armed === false));

await app.send({ type: "project.new", discardChanges: true });
app.close();
