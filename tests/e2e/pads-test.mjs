// The drum kit's pads: choosing and playing one, a sound of the user's own on it (from the browser
// and by command), its settings, undo, the exported sound, reset and reopening.
// Usage: node pads-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "pads");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons: type === "mouseReleased" ? 0 : 1, clickCount: 1 });
const click = async (js) => {
  const b = await box(js);
  if (!b) throw new Error(`Nothing to click: ${js}`);
  await mouse("mousePressed", b.left + b.width / 2, b.top + b.height / 2);
  await mouse("mouseReleased", b.left + b.width / 2, b.top + b.height / 2);
};
const key = async (k, code, vk) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk });
};
const one = (s) => `document.querySelector(${JSON.stringify(s)})`;
const pad = (note) => one(`.drum-pad[data-note="${note}"]`);
const dial = (setting) => one(`.pad-knobs [data-setting="${setting}"] .knob-dial`);

fs.rmSync(scratch, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });
/** A tone (mono, 16-bit, 48 kHz). */
const tone = (name, hz, seconds, level) => {
  const frames = Math.round(seconds * 48000), b = Buffer.alloc(44 + frames * 2);
  b.write("RIFF", 0); b.writeUInt32LE(36 + frames * 2, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22);
  b.writeUInt32LE(48000, 24); b.writeUInt32LE(96000, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(frames * 2, 40);
  for (let i = 0; i < frames; i++) b.writeInt16LE(Math.round(level * 32767 * Math.sin((2 * Math.PI * hz * i) / 48000)), 44 + i * 2);
  fs.writeFileSync(path.join(scratch, name), b);
  return path.join(scratch, name);
};
tone("My Snare.wav", 300, 1, 0.5);
const more = [tone("One.wav", 500, 0.2, 0.3), tone("Two.wav", 600, 0.2, 0.3)];

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const track = await app.send({ type: "track.add", kind: "instrument", preset: "drums" });
const kit = async () => (await state()).tracks[0].plugins[0];
const id = (await kit()).id;
const padOf = async (note) => (await kit()).pads.find((p) => p.note === note);
const clip = await app.send({ type: "clip.addMidi", trackId: track.id, start: 0, length: 4 });
await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 38, start: 0, length: 0.1, velocity: 127 }] });

await waitFor(() => app.evaluate(`!!${one(".track-header .track-name")}`));
await click(one(".track-header .track-name"));
await key("d", "KeyD", 68);
check("the card shows sixteen pads", await waitFor(() => app.evaluate(`document.querySelectorAll(".drum-pad").length === 16`)));
await sleep(300); // the panel slides in
const [kick, crash] = [await box(pad(36)), await box(pad(48))];
check("the kick is at the bottom left", kick.left === crash.left && kick.top > crash.top);
check("every pad is in sight, and the card has no sideways scroll", await app.evaluate(`(() => {
  const body = ${pad(36)}.closest(".effect-card-body"), r = body.getBoundingClientRect();
  return body.scrollWidth <= body.clientWidth && [...body.querySelectorAll(".drum-pad")].every((p) => p.getBoundingClientRect().bottom <= r.bottom);
})()`));
check("…nor anything below its edge", await app.evaluate(`(() => { const b = ${pad(36)}.closest(".effect-card-body"); return b.scrollHeight <= b.clientHeight; })()`));
await click(pad(38));
check("pressing a pad chooses it", await waitFor(() => app.evaluate(`${pad(38)}.getAttribute("aria-pressed") === "true" && ${one(".pad-name")}.value === "Snare"`)));
await key("ArrowRight", "ArrowRight", 39);
check("an arrow key goes to the next pad", await waitFor(() => app.evaluate(`document.activeElement === ${pad(39)}`)));

// ---- Played live: a pad and a computer key are notes on the MIDI input, so they can be captured -------
const followed = (await app.send({ type: "midi.settings" })).followSelection;
await app.send({ type: "midi.set", followSelection: true });
check("the chosen kit plays live", await waitFor(async () => (await state()).tracks[0].live === true));
const hit = async (note, up) => {
  const b = await box(pad(note));
  const at = [b.left + b.width / 2, b.bottom - b.height * up];
  await mouse("mousePressed", ...at);
  await sleep(250);
  await mouse("mouseReleased", ...at);
  await sleep(250);
};
await hit(36, 0.9);
await hit(45, 0.1);
await app.evaluate(`document.activeElement?.blur()`);
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "k", code: "KeyK", windowsVirtualKeyCode: 75, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "k", code: "KeyK", windowsVirtualKeyCode: 75, modifiers: 2 });
check("with musical typing on, each pad names its key", await waitFor(() => app.evaluate(`${pad(36)}.querySelector("kbd")?.textContent === "A" && ${pad(51)}.querySelector("kbd")?.textContent === "P"`)));
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "s", code: "KeyS", windowsVirtualKeyCode: 83 });
check("a held key lights its pad", await waitFor(() => app.evaluate(`${pad(38)}.hasAttribute("data-held")`)));
await shot(app, "pads-typing");
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "s", code: "KeyS", windowsVirtualKeyCode: 83 });
check("…until it's let go", await waitFor(() => app.evaluate(`!${pad(38)}.hasAttribute("data-held")`)));
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "k", code: "KeyK", windowsVirtualKeyCode: 75, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "k", code: "KeyK", windowsVirtualKeyCode: 75, modifiers: 2 });
check("the keys go when it's off", await waitFor(() => app.evaluate(`!${one(".drum-pad kbd")}`)));
await sleep(300);
const captured = await app.send({ type: "midi.capture" });
const played = (await state()).tracks[0].clips.filter((c) => c.id !== clip.id || captured.ids?.includes(c.id)).flatMap((c) => c.notes);
const of = (pitch) => played.find((n) => n.pitch === pitch && n.velocity !== 127);
check("Capture has the pads and the key", captured.ok && !!of(36) && !!of(45) && !!of(38), JSON.stringify({ captured, played }));
check("louder near a pad's top", of(36)?.velocity > 110 && of(45)?.velocity < 70, JSON.stringify([of(36), of(45)]));
await app.send({ type: "edit.undo" });

// Behind an arpeggiator it is still a drum kit: the same keys play it, and a held one repeats.
const arp = await app.send({ type: "plugin.add", target: (await state()).tracks[0].id, effect: "arpeggiator" });
const rolled = await app.send({ type: "plugin.loadPreset", id: arp.id, name: "Repeat the notes, 1/16", builtIn: true });
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "k", code: "KeyK", windowsVirtualKeyCode: 75, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "k", code: "KeyK", windowsVirtualKeyCode: 75, modifiers: 2 });
await sleep(500);
check("with an arpeggiator before it, the pads keep their keys", rolled.ok && (await app.evaluate(`${pad(42)}.querySelector("kbd")?.textContent === "T"`)), JSON.stringify(rolled));
const latency = await app.send({ type: "midi.measureLatency" });
check("key to sound can be measured on a kit", latency.ok && latency.engineMs < 200, JSON.stringify(latency));
await app.evaluate(`window.__loud = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => { if (Math.max(...t.peakDb) > -40) window.__loud.push(performance.now()); }); true`);
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "t", code: "KeyT", windowsVirtualKeyCode: 84 });
await sleep(1500);
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "t", code: "KeyT", windowsVirtualKeyCode: 84 });
const loudFor = await app.evaluate(`window.__loud.length ? window.__loud.at(-1) - window.__loud[0] : 0`);
check("a held key keeps sounding (one closed hi-hat is over in a moment)", loudFor > 1000, `${Math.round(loudFor)} ms`);
await app.send({ type: "plugin.remove", id: arp.id });
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "k", code: "KeyK", windowsVirtualKeyCode: 75, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "k", code: "KeyK", windowsVirtualKeyCode: 75, modifiers: 2 });
await app.send({ type: "midi.set", followSelection: followed });

// ---- A sound from the browser ----------------------------------------------------------------------
const browserWas = (await app.send({ type: "browser.get" })).state;
await app.send({ type: "browser.addFolder", path: scratch });
if (!browserWas.open) await app.evaluate(`document.activeElement?.blur()`).then(() => key("b", "KeyB", 66));
const rowJs = (name) => `[...document.querySelectorAll(".browser-row")].find((r) => r.querySelector(".browser-name").textContent === ${JSON.stringify(name)})`;
if (!(await waitFor(() => app.evaluate(`!!${rowJs("My Snare.wav")}`), 500))) {
  await waitFor(() => app.evaluate(`!!${rowJs("pads")}`));
  await click(rowJs("pads"));
}
check("the browser lists the sound", await waitFor(() => app.evaluate(`!!${rowJs("My Snare.wav")}`)));
const marked = await app.evaluate(`(async () => {
  const row = ${rowJs("My Snare.wav")}, over = ${pad(38)}, at = { bubbles: true, cancelable: true, dataTransfer: new DataTransfer() };
  row.dispatchEvent(new DragEvent("dragstart", at));
  over.dispatchEvent(new DragEvent("dragover", at));
  await new Promise((r) => setTimeout(r, 100));
  const marked = over.hasAttribute("data-over");
  over.dispatchEvent(new DragEvent("drop", at));
  row.dispatchEvent(new DragEvent("dragend", at));
  return marked;
})()`);
check("a sound dragged over a pad marks it", marked);
check("dropped, it is the pad's, by its name", await waitFor(async () => (await padOf(38)).own && (await padOf(38)).name === "My Snare"), JSON.stringify(await padOf(38)));
await shot(app, "drum-pads");

// ---- Another kit ------------------------------------------------------------------------------------
const kitList = one(".drum-kit-all select"), before = await padOf(38);
check("the card names the kit", await waitFor(() => app.evaluate(`${kitList}?.selectedOptions[0].textContent === "Standard Kit"`)));
await app.evaluate(`(() => { const s = ${kitList}; Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, "value").set.call(s, "boom"); s.dispatchEvent(new Event("change", { bubbles: true })); return true; })()`);
check("choosing Boom Kit changes it", await waitFor(async () => (await kit()).kit.id === "boom"), JSON.stringify((await kit()).kit));
check("…and leaves a pad with its own sound alone", JSON.stringify(await padOf(38)) === JSON.stringify(before));
await sleep(200);
await shot(app, "drum-kit-choice");
await app.send({ type: "edit.undo" });
check("…in one undo step", (await kit()).kit.id === "" && JSON.stringify(await padOf(38)) === JSON.stringify(before));
check("a kit that isn't there is refused", !(await app.send({ type: "plugin.setKit", id: (await kit()).id, kit: "nothing" })).ok);

// ---- Its settings ----------------------------------------------------------------------------------
const turn = async (js, up) => {
  const b = await box(js), x = b.left + b.width / 2, y = b.top + b.height / 2;
  await mouse("mousePressed", x, y);
  for (const part of [0.3, 0.6, 1]) await mouse("mouseMoved", x, y - up * part);
  await mouse("mouseReleased", x, y - up);
};
await turn(dial("level"), -40);
check("the Level knob turns the pad down", await waitFor(async () => (await padOf(38)).gain < -10), `${(await padOf(38)).gain}`);
await app.send({ type: "edit.undo" });
check("…in one undo step", await waitFor(async () => (await padOf(38)).gain === 0 && (await padOf(38)).own), JSON.stringify(await padOf(38)));
await turn(dial("tune"), 24); // 160 pixels are its whole range, 48 semitones
check("the Tune knob goes in whole semitones", await waitFor(async () => (await padOf(38)).tune === 7), `${(await padOf(38)).tune}`);
await app.evaluate(`${dial("tune")}.querySelector("input").focus()`);
await key("ArrowUp", "ArrowUp", 38);
check("…one at a time with the arrow keys", await waitFor(async () => (await padOf(38)).tune === 8), `${(await padOf(38)).tune}`);
await app.send({ type: "plugin.setPad", id, note: 38, tune: 0 });
await turn(one('.drum-kit-all [data-param="level"] .knob-dial'), -20);
const wholeLevel = async () => (await kit()).params.find((p) => p.id === "level").value;
check("the whole kit has a Level of its own", await waitFor(async () => (await wholeLevel()) < -5), `${await wholeLevel()}`);
await app.send({ type: "edit.undo" });

// A drag of Level, then the arrow keys on Pan: two undo steps.
await app.send({ type: "plugin.setPad", id, note: 38, gain: -10, gesture: "start" });
await app.send({ type: "plugin.setPad", id, note: 38, gain: -12, gesture: "end" });
await app.send({ type: "plugin.setPad", id, note: 38, pan: 0.5, gesture: "update" });
await app.send({ type: "edit.undo" });
check("another setting is another undo step", (await padOf(38)).pan === 0 && (await padOf(38)).gain === -12, JSON.stringify(await padOf(38)));
await app.send({ type: "edit.undo" });

// A name typed, then another pad pressed without Enter.
await click(pad(41));
await waitFor(() => app.evaluate(`${one(".pad-name")}.value === "Low Floor Tom"`));
await click(one(".pad-name"));
await app.evaluate(`${one(".pad-name")}.select()`);
await app.call("Input.insertText", { text: "Boom" });
await click(pad(38));
check("a typed name is kept when another pad is pressed", await waitFor(async () => (await padOf(41)).name === "Boom" && (await padOf(38)).name === "My Snare"), (await padOf(41)).name);
await app.send({ type: "plugin.resetPad", id, note: 41 });

const exported = async (name) => {
  const out = path.join(scratch, name);
  const r = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
  if (!r.ok) return () => NaN;
  const buf = fs.readFileSync(out), data = buf.indexOf("data") + 8;
  return (from, to) => {
    let peak = 0;
    for (let i = data + Math.round(from * 48000) * 6; i + 3 <= Math.min(buf.length, data + Math.round(to * 48000) * 6); i += 6) peak = Math.max(peak, Math.abs(buf.readIntLE(i, 3) / 8388608));
    return peak;
  };
};
let peak = await exported("own.wav");
const steady = peak(0.5, 0.9);
check("the export has the sound, ringing for its second", steady > 0.05 && Math.abs(peak(0.1, 0.4) / steady - 1) < 0.05 && peak(1.05, 1.5) < 0.001, `${peak(0.1, 0.4).toFixed(3)} ${steady.toFixed(3)} ${peak(1.05, 1.5).toFixed(4)}`);
check("settings by command", (await app.send({ type: "plugin.setPad", id, note: 38, gain: -6, held: true, name: "Mine" })).ok && (await padOf(38)).name === "Mine");
peak = await exported("held.wav");
check("quieter, and stopped with its note", Math.abs(peak(0.01, 0.04) / steady - 0.5) < 0.05 && peak(0.2, 0.9) < 0.001, `${peak(0.01, 0.04).toFixed(3)} ${peak(0.2, 0.9).toFixed(4)}`);

// ---- Several files, and what can't be used ---------------------------------------------------------
check("several files fill the pads from there", (await app.send({ type: "plugin.loadPads", id, note: 50, paths: more })).ok && (await padOf(50)).name === "One" && (await padOf(51)).name === "Two");
const full = await app.send({ type: "plugin.loadPads", id, note: 51, paths: more });
check("one too many is said", full.ok && full.warnings.length === 1 && /no pads left/.test(full.warnings[0]), JSON.stringify(full));
fs.writeFileSync(path.join(scratch, "not.wav"), "no sound");
const bad = await app.send({ type: "plugin.loadPads", id, note: 36, paths: [path.join(scratch, "not.wav")] });
check("a file that isn't audio changes nothing", !bad.ok && !(await padOf(36)).own, bad.error);

// ---- The piano roll's rows -------------------------------------------------------------------------
const midi = await box(one(".clip"));
await app.evaluate(`document.querySelector(".clip").dispatchEvent(new MouseEvent("dblclick", { bubbles: true, clientX: ${midi?.left + 5}, clientY: ${midi?.top + 5} }))`);
check("the piano roll names the rows after the pads", await waitFor(() => app.evaluate(`[...document.querySelectorAll(".pr-key[data-pad]")].map((k) => k.textContent).join()`).then((n) => n.startsWith("One,One,Crash,") && n.includes(",Mine,"))),
  await app.evaluate(`[...document.querySelectorAll(".pr-key[data-pad]")].map((k) => k.textContent).join()`));
check("…with the pads in view and the notes beside them", await app.evaluate(`(() => {
  const view = document.querySelector(".piano-roll-scroll").getBoundingClientRect(), key = document.querySelector('.pr-key[aria-label="Mine"]').getBoundingClientRect(), note = document.querySelector(".pr-note").getBoundingClientRect();
  return key.top > view.top && key.bottom < view.bottom && Math.abs(key.top - note.top) < 2 && note.left >= key.right - 1;
})()`));
await sleep(300);
await shot(app, "drum-rows");

// ---- Saved, reopened, reset ------------------------------------------------------------------------
const song = path.join(scratch, "Pads.label");
await app.send({ type: "project.saveAs", path: song });
fs.rmSync(path.join(scratch, "My Snare.wav"));
await app.send({ type: "project.new", discardChanges: true });
check("the song opens again", (await app.send({ type: "project.open", path: song })).ok);
const again = await padOf(38);
check("with the pad as it was, its sound kept in the song", again.own && !again.missing && again.name === "Mine" && again.gain === -6, JSON.stringify(again));
await app.send({ type: "plugin.resetPad", id: (await kit()).id, note: 38 });
check("Reset brings the standard snare back", !(await padOf(38)).own && (await padOf(38)).name === "Snare" && (await padOf(38)).gain === 0);

// Everything as it was found.
// The panel goes back to its places first: it remembers its folder while Label runs, for the next suite too.
for (let i = 0; i < 20 && (await app.evaluate(`!!${one("[aria-label='Up one folder']")}`)); i++) {
  await click(one("[aria-label='Up one folder']"));
  await sleep(100);
}
await app.send({ type: "browser.removeFolder", path: scratch });
if (!browserWas.open) await app.evaluate(`document.activeElement?.blur()`).then(() => key("b", "KeyB", 66));
await app.send({ type: "browser.setState", state: browserWas });
// The piano roll covers the effects panel: it is back when its clip is gone.
await app.send({ type: "project.new", discardChanges: true });
await waitFor(() => app.evaluate(`!${one(".piano-roll")}`));
await sleep(200);
await app.evaluate(`document.activeElement?.blur()`);
if (await app.evaluate(`!!${one(".effects-panel")}`)) await key("d", "KeyD", 68);
check("the panels are as they were", await waitFor(() => app.evaluate(`!${one(".effects-panel")} && !!${one(".browser")} === ${!!browserWas.open}`)));
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
