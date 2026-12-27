// The piano roll's right-click menu and whole chords: chords from one click or from notes, legato,
// strum, chop, a drum row filled and moved, each one undo step.
// Usage: node note-tools-test.mjs (app running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};
const box = (js) => app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const press = async ([x, y], button = "left", clickCount = 1) => {
  await app.call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button, buttons: button === "right" ? 2 : 1, clickCount });
  await app.call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button, buttons: 0, clickCount });
};
const byText = (selector, text) => `[...document.querySelectorAll(${JSON.stringify(selector)})].find((e) => e.textContent.trim().startsWith(${JSON.stringify(text)}))`;
const click = async (js) => {
  if (!(await waitFor(() => app.evaluate(`!!(${js})`), 3000))) throw new Error(`Nothing to click: ${js}`);
  // Where it has come to rest: a new key adds buttons to the toolbar, which moves the rest along.
  let b = await box(js);
  for (let was = null; JSON.stringify(b) !== JSON.stringify(was); b = await box(js)) (was = b), await sleep(100);
  await press([b.left + b.width / 2, b.top + b.height / 2]);
};
const choose = (text) => click(byText("[role^=menuitem]", text));
/** A menu item's state: true when it can be chosen. */
const offered = (text) => app.evaluate(`(() => { const x = ${byText("[role^=menuitem]", text)}; return x ? !x.disabled : null; })()`);
const closeMenu = async () => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  await waitFor(() => app.evaluate(`!document.querySelector("[role=menu]")`));
};
const notes = async (track = 0) => (await state()).tracks[track].clips[0].notes;
const round = (x) => Math.round(x * 1000) / 1000;
const text = async (track) => (await notes(track)).map((n) => `${n.pitch}@${round(n.start)}+${round(n.length)}`).sort().join(" ");
const becomes = async (label, want, track) => check(label, await waitFor(async () => (await text(track)) === want, 3000), await text(track));
const undo = () => app.send({ type: "edit.undo" });
const open = async (id) => {
  await waitFor(() => app.evaluate(`!!document.querySelector('[data-clip-id="${id}"]')`));
  const c = await box(`document.querySelector('[data-clip-id="${id}"]')`);
  await press([c.left + 40, c.top + 40]);
  await press([c.left + 40, c.top + 40], "left", 2);
  await waitFor(() => app.evaluate(`!!document.querySelector(".pr-grid")`));
  await sleep(300);
};
/** A place in the grid (64 px a beat as it opens), its row scrolled into view. */
const at = async (pitch, beat) => {
  // The whole keyboard, or a kit's sixteen drums.
  const [top, row] = JSON.parse(await app.evaluate(`(() => {
    const s = document.querySelector(".piano-roll-scroll"), keys = document.querySelectorAll(".pr-key");
    const row = keys[0].getBoundingClientRect().height, top = ((keys.length === 128 ? 127 : 51) - ${pitch}) * row;
    s.scrollTop = top - s.clientHeight / 2;
    return JSON.stringify([top, row]);
  })()`));
  await sleep(80);
  const grid = await box(`document.querySelector(".pr-grid")`);
  return [grid.left + beat * 64, grid.top + top + row / 2];
};

// ---- Notes on an instrument ------------------------------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "tempo.set", bpm: 120 });
const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const clip = await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 4 });
await open(clip.id);

const chordButton = byText(".piano-roll button", "Chord");
await click(chordButton);
check("without a key, no chords in the key", (await offered("Triad in key")) === null && (await offered("Minor 7th")) === true);
await choose("Minor 7th");
await press(await at(60, 0.1));
await becomes("one click writes the whole chord", "60@0+1 63@0+1 67@0+1 70@0+1");
await undo();
await becomes("…and one undo takes it back", "");

const key = await app.send({ type: "song.setKey", root: 0, scale: "Major" });
check("the song gets a key", key.ok, key.error);
await click(byText(".piano-roll button", "Minor 7th"));
await choose("One note");
await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 62, start: 0, length: 0.5, velocity: 90 }, { pitch: 67, start: 2, length: 1, velocity: 90 }] });
await waitFor(async () => (await app.evaluate(`document.querySelectorAll("[data-note]").length`)) >= 2);
await press(await at(62, 0.2), "right");
check("right-clicking a note opens its menu", await waitFor(() => app.evaluate(`!!document.querySelector("[role=menu]")`)));
check("…what would change nothing can't be chosen", (await offered("Join Notes")) === false && (await offered("Strum Chords")) === false && (await offered("Legato")) === false);
await shot(app, "note-menu");
await choose("Make Chords: Triad in key");
await becomes("a note becomes a chord in the key (D is minor)", "62@0+0.5 65@0+0.5 67@2+1 69@0+0.5");

await app.evaluate(`document.activeElement?.blur(); true`);
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "a", code: "KeyA", windowsVirtualKeyCode: 65, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "a", code: "KeyA", windowsVirtualKeyCode: 65, modifiers: 2 });
await press(await at(62, 0.2), "right");
await choose("Legato");
await becomes("legato reaches the next note, for all that are selected", "62@0+2 65@0+2 67@2+1 69@0+2");
await press(await at(62, 0.2), "right");
await choose("Strum Chords");
await becomes("strum spreads the chord", "62@0+2 65@0.042+1.958 67@2+1 69@0.083+1.917");
await undo();
await press(await at(67, 2.2), "right");
await choose("Humanize");
check("humanize moves them a little", await waitFor(async () => (await notes()).some((n) => Math.abs(n.start - Math.round(n.start)) > 1e-4) && (await notes()).every((n) => Math.abs(n.start - Math.round(n.start)) < 0.03)), await text());
await undo();
await press(await at(80, 1), "right");
check("empty space offers Paste and Select All", (await offered("Select All Notes")) === true && (await offered("Paste")) !== null);
await closeMenu();
check("…and the menu's Escape leaves the editor open", await app.evaluate(`!!document.querySelector(".pr-grid")`));

// ---- A drum's row ----------------------------------------------------------------------------------
const drums = await app.send({ type: "track.add", kind: "instrument", preset: "drums" });
const beat = await app.send({ type: "clip.addMidi", trackId: drums.id, start: 0, length: 2 });
await open(beat.id);
await waitFor(() => app.evaluate(`!!document.querySelector(".pr-grid[data-steps]")`));
await press(await at(36, 0.1), "right");
await shot(app, "note-tools-drum-row");
await choose("Fill Every 4 Steps");
await becomes("a drum's row filled on every beat of the clip", "36@0+0.25 36@1+0.25 36@2+0.25 36@3+0.25", 1);
const name = await box(`document.querySelector('.pr-key[aria-label="Kick"]')`);
await press([name.left + 20, name.top + 7], "right");
await choose("Move One Step Earlier");
await becomes("the drum's name has the menu too: a step earlier, the first goes round", "36@0.75+0.25 36@1.75+0.25 36@2.75+0.25 36@3.75+0.25", 1);
await press(await at(36, 0.1), "right");
await choose("Clear Kick");
await becomes("cleared", "", 1);
check("no chords for a drum kit", !(await app.evaluate(`!!(${chordButton})`)));

await app.send({ type: "project.new", discardChanges: true });
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
