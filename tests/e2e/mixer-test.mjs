import { fileURLToPath } from "node:url";
// Mixer: open with X, add/edit/bypass/remove effects, one undo step per drag, master limiter
// on export, per-track meters. Usage: node mixer-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";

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
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(350);
};

// A hot instrument track: chord at +6 dB on the track.
await app.send({ type: "project.new", discardChanges: true });
const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 3 });
await app.send({ type: "clip.setNotes", id: c.id, notes: [48, 55, 60, 64, 67].map((pitch) => ({ pitch, start: 0, length: 5, velocity: 127 })) });
await app.send({ type: "track.setVolume", id: t.id, db: 12 });

// X opens the mixer.
await key("x", "KeyX", 88);
check("X opens the mixer", (await box(`document.querySelector(".mixer")`)) !== null);

// Add an EQ from the strip's "+ Effect" menu.
await click(await box(`document.querySelector(".strip:not(.strip-master) .insert-add")`));
await click(await box(`[...document.querySelectorAll("[role=menuitem]")].find(e => e.textContent === "EQ")`));
let s = await state();
check("+ Effect adds an EQ to the track", s.tracks[0].plugins.some((p) => p.name === "EQ"), s.tracks[0].plugins.map((p) => p.name).join(","));
const eq = s.tracks[0].plugins.find((p) => p.name === "EQ");

// Edit it: click the insert, turn the first knob (start/update/end), then undo once.
await click(await box(`[...document.querySelectorAll(".insert-name")].find(e => e.textContent === "EQ")`));
check("clicking an effect opens its editor", (await app.evaluate(`document.querySelector("dialog[open] h2")?.textContent`)) === "EQ");
const before = eq.params[0].value;
await click(await box(`document.querySelector("dialog[open] .eq-bands button")`)); // the low shelf: its frequency is the EQ's first parameter
const eqDial = await box(`document.querySelector("dialog[open] .own-knob .knob-dial")`);
const x = eqDial.left + eqDial.width / 2, y = eqDial.top + eqDial.height / 2;
await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", buttons: 1, clickCount: 1 });
for (let i = 1; i <= 5; i++)
  await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y: y - 10 * i, button: "left", buttons: 1 });
await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y: y - 50, button: "left", buttons: 0, clickCount: 1 });
await sleep(400);
s = await state();
const after = s.tracks[0].plugins.find((p) => p.id === eq.id).params[0].value;
check("dragging a parameter changes it", Math.abs(after - before) > 1e-6, `${before} -> ${after}`);
await key("Escape", "Escape", 27);
await key("z", "KeyZ", 90, 2);
s = await state();
const undone = s.tracks[0].plugins.find((p) => p.id === eq.id)?.params[0].value;
check("one Ctrl+Z undoes the whole drag", Math.abs(undone - before) < 1e-6, `${undone}`);

// Presets and A/B (mixing step 2b), from the editor's preset bar. The preset is the real app's
// (in the user's Presets folder): deleted at the end, whatever happens in between.
const eqValue = async () => (await state()).tracks[0].plugins.find((p) => p.id === eq.id).params[0].value;
const setEq = (value) => app.send({ type: "plugin.setParam", id: eq.id, param: eq.params[0].id, value });
const presetName = "E2E Preset";
await app.send({ type: "plugin.deletePreset", id: eq.id, name: presetName });
try {
  const range = { min: eq.params[0].min, max: eq.params[0].max };
  await setEq(range.min + (range.max - range.min) * 0.8);
  const saved = await eqValue();
  await click(await box(`[...document.querySelectorAll(".insert-name")].find(e => e.textContent === "EQ")`));
  await click(await box(`document.querySelector("dialog[open] .preset-save")`));
  await app.call("Input.insertText", { text: presetName });
  await click(await box(`document.querySelector("dialog[open] .preset-name button[type=submit]")`));
  for (let i = 0; i < 20 && !(await app.evaluate(`!!document.querySelector("dialog[open] .preset-save")`)); i++) await sleep(100);
  check("Save Preset… saves it, and the keyboard goes back to the bar", (await app.evaluate(`document.activeElement?.className ?? ""`)) === "preset-save");
  await setEq(range.min + (range.max - range.min) * 0.2);
  // Load it from the Presets menu.
  await click(await box(`document.querySelector("dialog[open] .preset-pick")`));
  const listed = await app.evaluate(`[...document.querySelectorAll("[role=menuitem]")].map((e) => e.textContent)`);
  check("the Presets menu lists it", listed.includes(presetName), JSON.stringify(listed));
  await click(await box(`[...document.querySelectorAll("[role=menuitem]")].find((e) => e.textContent === ${JSON.stringify(presetName)})`));
  for (let i = 0; i < 20 && Math.abs((await eqValue()) - saved) > 1e-4; i++) await sleep(100);
  check("loading the preset brings its settings back", Math.abs((await eqValue()) - saved) < 1e-4, `${await eqValue()} vs ${saved}`);
  check("…as one undo step", (await state()).undoName === `Load Preset ${presetName}`, (await state()).undoName);
  await key("z", "KeyZ", 90, 2);
  check("…which undo takes back", Math.abs((await eqValue()) - saved) > 1e-3, `${await eqValue()}`);
  // Escape in the name field closes the field, not the editor.
  await click(await box(`document.querySelector("dialog[open] .preset-save")`));
  await key("Escape", "Escape", 27);
  check("Escape in the name field keeps the editor open", await app.evaluate(`!!document.querySelector("dialog[open] .preset-save")`));
  // A/B: the first switch copies A to B; a change on B; switching back plays A again; undo
  // puts the side back with the settings.
  const a = await eqValue();
  const side = async () => (await state()).tracks[0].plugins.find((p) => p.id === eq.id).compare;
  await click(await box(`document.querySelector("dialog[open] .preset-compare")`));
  for (let i = 0; i < 20 && (await side()) !== "B"; i++) await sleep(100);
  check("A/B switches to B (a copy of A)", (await side()) === "B" && Math.abs((await eqValue()) - a) < 1e-4);
  await setEq(range.min + (range.max - range.min) * 0.9);
  const b = await eqValue();
  await app.send({ type: "plugin.compare", id: eq.id });
  check("…and back to A, as it was", (await side()) === "A" && Math.abs((await eqValue()) - a) < 1e-4, `${await eqValue()} vs ${a}`);
  await app.send({ type: "edit.undo" }); // what undo does to A/B (the keys are checked above)
  check("undo of a switch puts B back, and says so", (await side()) === "B" && Math.abs((await eqValue()) - b) < 1e-4, `${await side()} ${await eqValue()}`);
  await app.send({ type: "plugin.compare", id: eq.id });
  check("…and A is still there to switch to", (await side()) === "A" && Math.abs((await eqValue()) - a) < 1e-4, `${await side()} ${await eqValue()} vs ${a}`);

  // One that comes with Label: listed after the user's own, one undo step, and the rest at its default.
  await setEq(range.min + (range.max - range.min) * 0.2);
  await click(await box(`document.querySelector("dialog[open] .preset-pick")`));
  await shot(app, "mixer-presets");
  await click(await box(`[...document.querySelectorAll("[role=menuitem]")].find((e) => e.textContent === "Telephone")`));
  const eqNow = async () => Object.fromEntries((await state()).tracks.flatMap((t) => t.plugins).find((p) => p.id === eq.id).params.map((p) => [p.id, p.value]));
  for (let i = 0; i < 20 && Math.abs((await eqNow())["Mid gain 1"] - 6) > 0.01; i++) await sleep(100);
  const phone = await eqNow();
  check("a built-in preset sets its values, and the rest go to their defaults", Math.abs(phone["Mid gain 1"] - 6) < 0.01 && Math.abs(phone["Low-pass gain"] + 20) < 0.01 && phone["Mid gain 2"] === 0, JSON.stringify(phone));
  check("…in one undo step", (await state()).undoName === "Load Preset Telephone", (await state()).undoName);
  await app.send({ type: "edit.undo" });
  check("…which puts the settings back", Math.abs((await eqNow())["Mid gain 1"] - 6) > 0.01);
  const wrong = await app.send({ type: "plugin.loadPreset", id: eq.id, name: "Punchy drums", builtIn: true });
  check("another effect's preset is refused", wrong.ok === false, JSON.stringify(wrong));

  // Deleting it, from the same menu: chosen and confirmed, and Escape on the way closes only that.
  const presetsNow = async () => (await app.send({ type: "plugin.presets", id: eq.id })).presets;
  const openDelete = async () => {
    await click(await box(`document.querySelector("dialog[open] .preset-pick")`));
    await click(await box(`[...document.querySelectorAll("[role=menuitem]")].find((e) => e.textContent === "Delete a Preset…")`));
  };
  await openDelete();
  await key("Escape", "Escape", 27);
  check("Escape in Delete a Preset keeps the preset and the editor", (await presetsNow()).includes(presetName) && (await app.evaluate(`document.activeElement?.className ?? ""`)).includes("preset-pick"), await app.evaluate(`document.activeElement?.className ?? ""`));
  const others = (await presetsNow()).filter((n) => n !== presetName);
  await openDelete();
  await app.evaluate(`(() => { const s = document.querySelector("dialog[open] .preset-delete select");
    Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, "value").set.call(s, ${JSON.stringify(presetName)}); s.dispatchEvent(new Event("change", { bubbles: true })); })()`);
  await shot(app, "mixer-preset-delete");
  await click(await box(`document.querySelector("dialog[open] .preset-delete button[type=submit]")`));
  for (let i = 0; i < 20 && (await presetsNow()).includes(presetName); i++) await sleep(100);
  check("Delete a Preset… deletes the one chosen, and no other", JSON.stringify(await presetsNow()) === JSON.stringify(others), JSON.stringify(await presetsNow()));
  await key("Escape", "Escape", 27);
} finally {
  await app.send({ type: "plugin.deletePreset", id: eq.id, name: presetName });
}

// The track's fader: a drag is one undo step too.
const faderBefore = (await state()).tracks[0].volumeDb;
const fader = await box(`document.querySelector(".strip:not(.strip-master) .fader")`);
const vertical = fader.height > fader.width;
const at = (f) => vertical ? { x: fader.left + fader.width / 2, y: fader.top + fader.height * f } : { x: fader.left + fader.width * (1 - f), y: fader.top + fader.height / 2 };
const dragFader = async () => {
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", ...at(0.15), button: "left", buttons: 1, clickCount: 1 });
  for (let i = 1; i <= 6; i++)
    await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", ...at(0.15 + (0.5 * i) / 6), button: "left", buttons: 1 });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", ...at(0.65), button: "left", buttons: 0, clickCount: 1 });
};
await dragFader();
await sleep(400);
const dragged = (await state()).tracks[0].volumeDb;
check("dragging the fader turns the track down", dragged < faderBefore - 6, `${faderBefore} -> ${dragged.toFixed(1)} dB`);
await key("z", "KeyZ", 90, 2);
const faderUndone = (await state()).tracks[0].volumeDb;
check("one Ctrl+Z puts the whole fader drag back", Math.abs(faderUndone - faderBefore) < 0.05, `${faderUndone.toFixed(2)} dB`);
// Let go, the fader follows the track again: the browser's late "change" (after most fast drags)
// must not start the drag over, which left the strip on an old level.
const faderShows = () => app.evaluate(`document.querySelector(".strip:not(.strip-master) .fader").value`).then(Number);
const landed = [];
for (let i = 0; i < 6; i++) {
  await dragFader();
  await sleep(300);
  const level = (await state()).tracks[0].volumeDb;
  await key("z", "KeyZ", 90, 2);
  const after = await state();
  landed.push([level.toFixed(1), after.tracks[0].volumeDb.toFixed(1), (await faderShows()).toFixed(1)]);
  // Seen twice in about a thousand, cause unknown: the undo that does nothing.
  if (Math.abs(after.tracks[0].volumeDb - faderBefore) > 0.05) {
    console.log(`NOTE  Ctrl+Z left the fader at ${after.tracks[0].volumeDb} (undo: ${after.undoName}, redo: ${after.redoName})`);
    await app.send({ type: "track.setVolume", id: t.id, db: faderBefore });
    await sleep(200);
  }
}
check("a fader let go stays where it was dropped, and the strip shows the track's level", landed.every(([level, now, shown]) => Math.abs(level - dragged) < 0.06 && Math.abs(shown - now) < 0.11), JSON.stringify([dragged, faderBefore, landed]));

// Sidechain (mixing steps 3 and 6): a Compressor's or a Gate's Key picks another track; one undo step.
const keyTrack = await app.send({ type: "track.add", kind: "audio" });
for (const [effect, name] of [["compressor", "Compressor"], ["gate", "Gate"]]) {
  const fx = await app.send({ type: "plugin.add", target: t.id, effect });
  const fxState = async () => (await state()).tracks[0].plugins.find((p) => p.id === fx.id);
  const slot = `[...document.querySelectorAll(".insert-name")].find(e => e.textContent === ${JSON.stringify(name)})`;
  for (let i = 0; i < 30 && !(await app.evaluate(`!!${slot}`)); i++) await sleep(100);
  await click(await box(slot));
  check(`a ${name}'s editor has a Key picker`, await app.evaluate(`!!document.querySelector("dialog[open] .effect-key select")`));
  check(`…offering the other track (${name})`, ((await fxState()).keySources ?? []).includes(keyTrack.id), JSON.stringify((await fxState()).keySources));
  await app.evaluate(`(() => { const s = document.querySelector("dialog[open] .effect-key select"); s.value = ${JSON.stringify(keyTrack.id)}; s.dispatchEvent(new Event("change", { bubbles: true })); return true; })()`);
  for (let i = 0; i < 20 && (await fxState()).key !== keyTrack.id; i++) await sleep(100);
  check(`picking it keys the ${name}`, (await fxState()).key === keyTrack.id && (await state()).undoName.startsWith(`${name} Key:`), `${(await fxState()).key} ${(await state()).undoName}`);
  await key("Escape", "Escape", 27);
  await app.send({ type: "edit.undo" });
  check(`…which undo takes away the ${name}'s key`, (await fxState()).key === "", JSON.stringify((await fxState()).key));
  if (effect === "compressor") {
    // The card shows how far it turns the sound down as the song plays, and 0 after.
    await app.send({ type: "plugin.setParam", id: fx.id, param: "threshold", value: -50 });
    await click(await box(slot));
    const reduction = () => app.evaluate(`document.querySelector("dialog[open] .reduction-number")?.textContent`);
    check("the Compressor's reduction is 0 while nothing plays", (await reduction()) === "0.0", String(await reduction()));
    await app.send({ type: "transport.play" });
    let shown = "0.0";
    for (let i = 0; i < 50 && !/^−([3-9]|\d\d)/.test(shown); i++) { await sleep(60); shown = await reduction(); }
    check("…and shows how far it turns the song down", /^−([3-9]|\d\d)/.test(shown), shown);
    await app.send({ type: "transport.stop" });
    for (let i = 0; i < 50 && (await reduction()) !== "0.0"; i++) await sleep(100);
    check("…going back to 0 after", (await reduction()) === "0.0", String(await reduction()));
    await key("Escape", "Escape", 27);
  }
  await app.send({ type: "plugin.remove", id: fx.id });
}
await app.send({ type: "track.delete", id: keyTrack.id });

// Moving effects (mixing step 2a): drag a slot within its strip; Alt-drag puts a copy; Escape
// cancels; Alt+Up/Down moves the focused one. The instrument stays first.
await app.send({ type: "plugin.add", target: t.id, effect: "reverb" });
const names = async () => (await state()).tracks[0].plugins.map((p) => p.name).join(",");
check("the strip lists the synth, EQ, Reverb", (await names()).endsWith("EQ,Reverb"), await names());
const slotBox = (name) => box(`[...document.querySelectorAll(".strip:not(.strip-master) .insert")].find(e => e.querySelector(".insert-name")?.textContent === ${JSON.stringify(name)})`);
// Drags a slot by its name to (toX, toY), then waits for the song to change (up to 2 s: a drop
// that changes nothing, as on the instrument, waits it out).
const dragSlot = async (name, toY, { toX, alt = false, escape = false } = {}) => {
  const from = await slotBox(name);
  const x = from.left + from.width / 2, y = from.top + from.height / 2;
  const endX = toX ?? x;
  const before = JSON.stringify((await state()).tracks.map((tr) => tr.plugins.map((p) => p.id)));
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", buttons: 1, clickCount: 1 });
  for (let i = 1; i <= 6; i++)
    await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x: x + ((endX - x) * i) / 6, y: y + ((toY - y) * i) / 6, button: "left", buttons: 1, modifiers: alt ? 1 : 0 });
  const line = await app.evaluate(`!!document.querySelector(".insert-drop-line")`);
  if (escape) await key("Escape", "Escape", 27);
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x: endX, y: toY, button: "left", buttons: 0, clickCount: 1, modifiers: alt ? 1 : 0 });
  for (let i = 0; i < 20 && JSON.stringify((await state()).tracks.map((tr) => tr.plugins.map((p) => p.id))) === before; i++) await sleep(100);
  return line;
};
const eqBox = await slotBox("EQ");
check("dragging shows where it will go", await dragSlot("Reverb", eqBox.top + 3));
check("…and drops it there, before the EQ", (await names()).endsWith("Reverb,EQ"), await names());
check("…as one undo step", (await state()).undoName === "Move Reverb", (await state()).undoName);
check("the release doesn't open the effect", (await app.evaluate(`!!document.querySelector("dialog[open]")`)) === false);
const synthBox = await slotBox((await state()).tracks[0].plugins[0].name);
await dragSlot("EQ", synthBox.top + 2);
check("nothing goes above the instrument", (await names()).endsWith("EQ,Reverb") && !(await names()).startsWith("EQ"), await names());
await dragSlot("Reverb", (await slotBox("EQ")).top + 3, { escape: true });
check("Escape cancels a drag", (await names()).endsWith("EQ,Reverb"), await names());
await dragSlot("EQ", (await slotBox("Reverb")).bottom + 6, { alt: true });
check("Alt-drag puts a copy", (await names()).endsWith("EQ,Reverb,EQ") && (await state()).undoName === "Copy EQ", await names());
await key("z", "KeyZ", 90, 2);
await app.evaluate(`[...document.querySelectorAll(".strip:not(.strip-master) .insert-name")].find(e => e.textContent === "EQ").focus(); true`);
await key("ArrowDown", "ArrowDown", 40, 1);
check("Alt+Down moves the focused effect", (await names()).endsWith("Reverb,EQ"), await names());
await key("ArrowUp", "ArrowUp", 38, 1);
check("…and Alt+Up back", (await names()).endsWith("EQ,Reverb"), await names());
check("…keeping the keyboard on it", (await app.evaluate(`document.activeElement?.textContent ?? ""`)) === "EQ");
// Onto another track's strip.
const other = await app.send({ type: "track.add", kind: "audio" });
for (let i = 0; i < 30 && !(await app.evaluate(`!!document.querySelector(".inserts[data-target='${other.id}']")`)); i++) await sleep(100);
const otherInserts = await box(`document.querySelector(".inserts[data-target='${other.id}']")`);
await dragSlot("Reverb", otherInserts.top + 4, { toX: otherInserts.left + otherInserts.width / 2 });
s = await state();
check("an effect dragged onto another track's strip moves there", s.tracks.find((tr) => tr.id === other.id)?.plugins.some((p) => p.name === "Reverb") && !(await names()).includes("Reverb"), JSON.stringify(s.tracks.map((tr) => tr.plugins.map((p) => p.name))));
await key("z", "KeyZ", 90, 2);
await app.send({ type: "track.delete", id: other.id });
await app.send({ type: "plugin.remove", id: (await state()).tracks[0].plugins.find((p) => p.name === "Reverb").id });

// Bypass and remove.
// (The first slot on an instrument track is the synth itself; bypass the EQ.)
await click(await box(`[...document.querySelectorAll(".strip:not(.strip-master) .insert")].find(e => e.textContent.includes("EQ")).querySelector(".insert-power")`));
s = await state();
check("the power button bypasses the effect", s.tracks[0].plugins.find((p) => p.id === eq.id)?.enabled === false);
await app.send({ type: "plugin.remove", id: eq.id });
s = await state();
check("removing an effect", !s.tracks[0].plugins.some((p) => p.id === eq.id));

// Master limiter keeps the hot mix under -1 dBFS in an export.
await click(await box(`document.querySelector(".strip-master .insert-add")`));
await click(await box(`[...document.querySelectorAll("[role=menuitem]")].find(e => e.textContent === "Limiter")`));
s = await state();
check("+ Effect on the master adds a Limiter", s.master.plugins.some((p) => p.name === "Limiter"));
const out = path.join(scratch, "limited.wav");
fs.rmSync(out, { force: true });
const r = await app.send({ type: "project.export", format: "wav", bitDepth: 32, sampleRate: 48000, path: out });
check("export with a master limiter", r.ok, r.error ?? "");
const buf = fs.readFileSync(out);
let dataAt = buf.indexOf("data") + 8, peak = 0;
for (let i = dataAt; i + 4 <= buf.length; i += 4) peak = Math.max(peak, Math.abs(buf.readFloatLE(i)));
const peakDb = 20 * Math.log10(peak);
check("exported peak stays at or under the -1 dB ceiling", peakDb <= -0.99, `${peakDb.toFixed(2)} dBFS`);

// Per-track meters move during playback.
await app.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "transport.play" });
await sleep(1000);
// Momentary loudness needs 0.4 s of sound, and a first run after a build can start playing late.
for (let i = 0; i < 30 && !(await app.evaluate("window.__ticks.some((tk) => tk.loudness?.momentary != null)")); i++) await sleep(100);
// The track's own meter in the track list: how far its cover is drawn back (1 = silent).
const headerCover = () => app.evaluate(`(() => { const c = document.querySelector('.track-rows[data-track="${t.id}"] .channel-meter-cover'); return c ? parseFloat(getComputedStyle(c).backgroundSize.split(" ")[1]) / 100 : null; })()`);
const coverPlaying = await headerCover();
await app.send({ type: "transport.stop" });
const ticks = await app.evaluate("window.__ticks");
const trackPeak = Math.max(-100, ...ticks.map((tk) => Math.max(...(tk.levels?.[t.id] ?? [-100]))));
const lastTick = ticks.filter((tk) => tk.playing).slice(-1).map((tk) => JSON.stringify({ position: tk.position, master: tk.peakDb, levels: tk.levels }))[0] ?? "no playing tick";
check("the track list's meter shows the level while playing", coverPlaying !== null && coverPlaying < 0.6, String(coverPlaying));
check("per-track levels arrive while playing", trackPeak > -30, `${trackPeak.toFixed(1)} dB` + (trackPeak > -30 ? "" : `; last tick ${lastTick}`));
// Loudness (mixing step 5): the ticks carry it and the master strip shows it.
const loudTicks = ticks.filter((tk) => tk.loudness && tk.loudness.momentary !== null);
const lastLoud = loudTicks.slice(-1)[0]?.loudness;
check("ticks carry live loudness while playing", !!lastLoud && lastLoud.momentary > -40 && lastLoud.integrated !== null && lastLoud.truePeak !== null, JSON.stringify(lastLoud));
const readout = await app.evaluate(`document.querySelector(".strip-master .loudness .loudness-integrated")?.textContent ?? ""`);
check("the master strip shows the integrated loudness", /^-?\d+\.\d LUFS$/.test(readout.trim()), readout);
// Momentary and short-term fall away after the stop (short-term once the sound has left its 3 s
// window, after any effect's tail), and the readout follows.
const msText = () => app.evaluate(`document.querySelector(".strip-master .loudness .loudness-row")?.textContent ?? ""`);
for (let i = 0; i < 100 && (await msText()) !== "M –S –"; i++) await sleep(100);
check("after a stop, M and S clear", (await msText()) === "M –S –", await msText());
// Recording from the top starts it again too, as playing does (an armed instrument track: no microphone).
await app.send({ type: "track.setArm", id: t.id, on: true });
await app.send({ type: "transport.seek", time: 0 });
await sleep(200);
await app.evaluate("window.__ticks = []; true");
await app.send({ type: "transport.record" });
await sleep(700);
await app.send({ type: "transport.stop" });
await app.send({ type: "track.setArm", id: t.id, on: false });
const recordTicks = await app.evaluate("window.__ticks.filter((tk) => tk.playing).map((tk) => tk.loudness?.integrated ?? null)");
check("recording from the top starts the integrated loudness again", recordTicks.length > 0 && recordTicks[0] === null, JSON.stringify(recordTicks.slice(0, 5)));
// The last notes ring on after the stop: wait for silence, or the meter measures them after the click.
for (let i = 0; i < 100 && (await msText()) !== "M –S –"; i++) await sleep(100);
await click(await box(`document.querySelector(".strip-master .loudness")`));
check("clicking it starts the integrated loudness again", (await app.evaluate(`document.querySelector(".strip-master .loudness .loudness-integrated")?.textContent ?? ""`)).startsWith("–"));
// …in the engine too, not only on screen: the next tick (a seek sends one) has none.
await app.evaluate("window.__ticks = []; true");
await app.send({ type: "transport.seek", time: 0.5 });
for (let i = 0; i < 40 && !(await app.evaluate("window.__ticks.length")); i++) await sleep(50);
const afterReset = await app.evaluate("window.__ticks.slice(-1)[0]?.loudness ?? null");
check("…in the engine too", afterReset !== null && afterReset.integrated === null && afterReset.truePeak === null, JSON.stringify(afterReset));

// ---- Channel basics (mixing step 1): Ø, input trim, a pre-fader send ----------------------------
const strip = `[...document.querySelectorAll(".strip:not(.strip-master)")].find((e) => e.querySelector(".strip-name")?.textContent === ${JSON.stringify((await state()).tracks[0].name)})`;
await click(await box(`${strip}.querySelector(".toggle-invert")`));
s = await state();
check("Ø on the strip inverts the track's phase", s.tracks[0].invert === true && s.undoName === "Invert Phase", `${s.tracks[0].invert} ${s.undoName}`);
check("…and shows pressed", await app.evaluate(`${strip}.querySelector(".toggle-invert").getAttribute("aria-pressed") === "true"`));
await app.send({ type: "edit.undo" });
check("…one undo puts it back", (await state()).tracks[0].invert === false);
check("the strip has an input trim", await app.evaluate(`!!${strip}.querySelector('input[aria-label^="Input trim for"]')`));
await app.send({ type: "track.setTrim", id: t.id, db: -4.5 });
s = await state();
check("track.setTrim sets it, in one undo step", Math.abs(s.tracks[0].trimDb + 4.5) < 0.01 && s.undoName === "Track Trim", `${s.tracks[0].trimDb} ${s.undoName}`);
check("…and it can have a lane", !!s.tracks[0].automation.trim);
const trimShown = () => app.evaluate(`${strip}.querySelector(".strip-trim .knob-value")?.textContent ?? ""`);
for (let i = 0; i < 40 && (await trimShown()) !== "-4.5 dB"; i++) await sleep(100);
check("…its value shows on the strip", (await trimShown()) === "-4.5 dB", await trimShown());
await app.send({ type: "edit.undo" });
s = await state();
check("…one undo takes it away again (the input stage too)", Math.abs(s.tracks[0].trimDb ?? 0) < 0.01 && s.tracks[0].automation.trim === "", JSON.stringify([s.tracks[0].trimDb, s.tracks[0].automation.trim]));
await app.send({ type: "edit.redo" });
s = await state();
check("…and redo brings it back at -4.5 dB", Math.abs(s.tracks[0].trimDb + 4.5) < 0.01, `${s.tracks[0].trimDb}`);
await app.send({ type: "edit.undo" });
check("a click on the trim at 0 dB changes nothing", (await app.send({ type: "track.setTrim", id: t.id, db: 0, gesture: "start" })).ok && (await state()).tracks[0].automation.trim === "");
// The knob itself: dragged up it turns up (160 px is its whole 48 dB), as one undo step.
const dial = await box(`${strip}.querySelector(".strip-trim .knob-dial")`);
const dx = dial.left + dial.width / 2, dy = dial.top + dial.height / 2;
await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x: dx, y: dy, button: "left", buttons: 1, clickCount: 1 });
for (const up of [10, 20, 30, 40]) await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x: dx, y: dy - up, button: "left", buttons: 1 });
await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x: dx, y: dy - 40, button: "left", buttons: 0, clickCount: 1 });
await sleep(300);
s = await state();
check("dragging the trim knob up 40 px turns it up 12 dB", Math.abs(s.tracks[0].trimDb - 12) < 0.05, `${s.tracks[0].trimDb}`);
await app.evaluate(`${strip}.querySelector(".strip-trim input").focus()`);
for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: "ArrowRight", code: "ArrowRight", windowsVirtualKeyCode: 39 });
await sleep(300);
check("...and an arrow key turns it a little", (await state()).tracks[0].trimDb > 12.1, `${(await state()).tracks[0].trimDb}`);
for (let i = 0; i < 5 && Math.abs((await state()).tracks[0].trimDb ?? 0) > 0.01; i++) await app.send({ type: "edit.undo" });
check("...undone, it is back at 0 dB", Math.abs((await state()).tracks[0].trimDb ?? 0) < 0.01);
const trimLane = await app.send({ type: "automation.show", trackId: t.id, key: `${t.id}/trim`, on: true });
s = await state();
check("the Trim lane opens on a track never trimmed", trimLane.ok && s.tracks[0].automation.lanes.some((l) => l.name === "Trim" && l.shown), JSON.stringify(s.tracks[0].automation.lanes.map((l) => l.name)));
await app.send({ type: "automation.show", trackId: t.id, key: s.tracks[0].automation.trim, on: false });
// Where the track plays: the arrow at the bottom of its strip.
const outputText = () => app.evaluate(`${strip}.querySelector(".strip-output")?.textContent`);
check("a track plays into the master at first", (await outputText()) === "Master", await outputText());
await click(await box(`${strip}.querySelector(".strip-output")`));
await sleep(200);
const outputMenu = await app.evaluate(`[...document.querySelectorAll('[role^="menuitem"]')].map((e) => e.textContent)`);
check("its menu has the master and a new bus", outputMenu.some((m) => m.includes("Master")) && outputMenu.some((m) => m.includes("New Bus")), JSON.stringify(outputMenu));
await app.evaluate(`[...document.querySelectorAll('[role^="menuitem"]')].find((e) => e.textContent.includes("New Bus")).click()`);
await sleep(500);
s = await state();
const intoBus = s.tracks.find((x) => x.kind === "bus" && x.id === s.tracks[0].outputId);
check("New Bus makes one, and the track plays into it", !!intoBus && s.undoName === "Change Track Output", JSON.stringify([s.tracks[0].outputId, s.undoName]));
check("…the strip says so", (await outputText()) === intoBus?.name, await outputText());
await shot(app, "mixer-output");
// The bus's own strip says where it plays; the menu doesn't offer the bus itself.
const busStrip = `[...document.querySelectorAll(".strip")].find((e) => e.querySelector(".sends-bus .strip-output"))`;
check("the bus's strip has one too", (await app.evaluate(`${busStrip}?.querySelector(".strip-output").textContent`)) === "Master");
await click(await box(`${busStrip}.querySelector(".strip-output")`));
await sleep(200);
const busMenu = await app.evaluate(`[...document.querySelectorAll('[role^="menuitem"]')].map((e) => e.textContent)`);
check("a bus isn't offered itself", busMenu.some((m) => m.includes("Master")) && !busMenu.some((m) => m.includes(intoBus.name)), JSON.stringify(busMenu));
await app.evaluate(`[...document.querySelectorAll('[role^="menuitem"]')].find((e) => e.textContent.includes("New Bus")).click()`);
await sleep(500);
s = await state();
const outer = s.tracks.find((x) => x.id === intoBus.id)?.outputId;
check("a bus can play into a new bus", !!outer && outer !== intoBus.id, outer);
const circle = await app.send({ type: "track.setOutput", id: outer, busId: intoBus.id });
check("…which can't play back into it", !circle.ok && circle.error.includes("already plays into"), circle.error);
await shot(app, "mixer-nested");
await app.send({ type: "edit.undo" });
await sleep(300);
await app.send({ type: "edit.undo" });
await sleep(400);
s = await state();
check("one undo takes both back", !s.tracks[0].outputId && !s.tracks.some((x) => x.kind === "bus" && x.id === intoBus?.id) && (await outputText()) === "Master", await outputText());
// A folder plays into a bus from its own strip; the track in it still says its folder.
await app.send({ type: "track.add", kind: "folder", tracks: [s.tracks[0].id] });
await sleep(400);
const folderStrip = `document.querySelector('.strip[data-kind="folder"]')`;
check("a folder's strip says where it plays", (await app.evaluate(`${folderStrip}?.querySelector(".strip-output")?.textContent`)) === "Master");
await click(await box(`${folderStrip}.querySelector(".strip-output")`));
await sleep(200);
await app.evaluate(`[...document.querySelectorAll('[role^="menuitem"]')].find((e) => e.textContent.includes("New Bus")).click()`);
await sleep(500);
s = await state();
const folderTrack = s.tracks.find((x) => x.kind === "folder");
const folderBus = s.tracks.find((x) => x.kind === "bus" && x.id === folderTrack.outputId);
check("New Bus makes one, and the folder plays into it", !!folderBus && (await app.evaluate(`${folderStrip}.querySelector(".strip-output").textContent`)) === folderBus.name, folderTrack.outputId);
await shot(app, "mixer-folder-output");
await app.send({ type: "folder.setVca", id: folderTrack.id, on: true });
await sleep(400);
check("a VCA has no output of its own", await app.evaluate(`!${folderStrip}.querySelector(".strip-output")`));
for (let i = 0; i < 3; i++) await app.send({ type: "edit.undo" });
await sleep(400);
s = await state();
check("undo takes the folder and its bus back", !s.tracks.some((x) => x.kind === "folder" || x.id === folderBus?.id));

const sendTo = await app.send({ type: "send.add", trackId: t.id, newBus: true });
await waitForSend();
async function waitForSend() {
  for (let i = 0; i < 40 && !(await app.evaluate(`!!${strip}.querySelector(".send-pre")`)); i++) await sleep(100);
}
check("a send has a Pre switch, off (post-fader) at first", (await app.evaluate(`${strip}.querySelector(".send-pre")?.getAttribute("aria-pressed")`)) === "false");
await click(await box(`${strip}.querySelector(".send-pre")`));
s = await state();
check("Pre puts the send before the fader", s.tracks[0].sends[0]?.pre === true && s.undoName === "Pre-Fader Send", JSON.stringify(s.tracks[0].sends));
check("…and shows pressed", (await app.evaluate(`${strip}.querySelector(".send-pre")?.getAttribute("aria-pressed")`)) === "true");
// What plays follows: with the track's fader all the way down, the bus still hears a pre-fader send.
const busLevel = async () => {
  await app.evaluate(`window.__busTicks = []; window.__busListening ??= window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__busTicks.push(t.levels?.[${JSON.stringify(sendTo.busId)}] ?? [-100, -100])); true`);
  await app.send({ type: "transport.seek", time: 0 });
  await app.send({ type: "transport.play" });
  await sleep(900);
  await app.send({ type: "transport.stop" });
  return Math.max(-100, ...(await app.evaluate("window.__busTicks")).map((l) => Math.max(...l)));
};
await app.send({ type: "track.setVolume", id: t.id, db: -100 });
const preLevel = await busLevel();
check("…the bus hears it with the track's fader down", preLevel > -40, `${preLevel.toFixed(1)} dB`);
await app.send({ type: "send.setPre", id: sendTo.id, on: false });
await sleep(300); // Tracktion rebuilds what plays a moment later (asynchronously)
const postLevel = await busLevel();
check("…and post-fader again, it doesn't", postLevel < -80, `${postLevel.toFixed(1)} dB ` + JSON.stringify(await app.evaluate("window.__busTicks.map((l) => Math.round(Math.max(...l)))")));
await app.send({ type: "send.setPre", id: sendTo.id, on: true });
await app.send({ type: "track.setVolume", id: t.id, db: 12 });
const saved = path.join(scratch, "Channel.label");
fs.rmSync(saved, { recursive: true, force: true });
await app.send({ type: "track.setInvert", id: t.id, on: true });
await app.send({ type: "project.saveAs", path: saved });
const savedJson = JSON.parse(fs.readFileSync(path.join(saved, "project.json"), "utf8"));
check("project.json keeps invert and the pre-fader send", savedJson.tracks[0].invert === true && savedJson.tracks[0].sends[0]?.pre === true, JSON.stringify(savedJson.tracks[0].sends));
await app.send({ type: "send.remove", id: sendTo.id });

await key("x", "KeyX", 88);
check("X closes the mixer", (await box(`document.querySelector(".mixer")`)) === null);

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
