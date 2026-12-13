// Note editing in the piano roll (arranging step 6a): copy / cut / paste, duplicate, split, join,
// and Quantize's strength and swing. Each is one undo step.
// Usage: node notes-test.mjs   (expects the app already running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1, modifiers = 0) =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount, modifiers });
const click = async (x, y, clickCount = 1) => { await mouse("mousePressed", x, y, 1, clickCount); await mouse("mouseReleased", x, y, 0, clickCount); await sleep(250); };
const CTRL = 2;
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(350);
};
const letter = (c, modifiers = 0) => key(c, `Key${c.toUpperCase()}`, c.toUpperCase().charCodeAt(0), modifiers);
const close = (a, b) => Math.abs(a - b) < 1e-6;
const summary = (notes) => JSON.stringify(notes.map((n) => [n.pitch, +n.start.toFixed(4), +n.length.toFixed(4), ...(n.lyric ? [n.lyric] : [])]));

await app.send({ type: "project.new", discardChanges: true });
await sleep(300);
const bpm = (await state()).bpm;
const seekBeat = (beat) => app.send({ type: "transport.seek", time: (beat * 60) / bpm });
const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: (8 * 60) / bpm });
const notesNow = async () => (await state()).tracks.find((x) => x.id === t.id).clips[0].notes.slice().sort((a, b) => a.start - b.start || a.pitch - b.pitch);
const setNotes = async (notes) => {
  await app.send({ type: "clip.setNotes", id: c.id, notes: notes.map(([pitch, start, length]) => ({ pitch, start, length, velocity: 100 })) });
  await sleep(300);
};
const selectedCount = () => app.evaluate(`document.querySelectorAll('.piano-roll [data-note][data-selected="true"]').length`);

let clipBox = null;
for (let i = 0; i < 50 && !clipBox; i++) {
  await sleep(100);
  clipBox = await rect(`[data-clip-id="${c.id}"]`);
}
await click(clipBox.left + 40, clipBox.top + 40, 2);
await sleep(500);
check("the piano roll opens", (await rect(".piano-roll")) !== null);

// ---- With no notes selected, note keys never act on the clip being edited ------------------------
await setNotes([[60, 0, 1], [64, 1, 1]]);
const clipsNow = async () => (await state()).tracks.find((x) => x.id === t.id).clips.length;
await seekBeat(0.5);
await sleep(300);
for (const [k, mods] of [["x", CTRL], ["d", CTRL], ["s", 0], ["v", CTRL]]) await letter(k, mods);
check("with no notes selected, Ctrl+X / Ctrl+D / S / Ctrl+V leave the clip alone",
  (await clipsNow()) === 1 && (await state()).tracks.find((x) => x.id === t.id).clips[0].id === c.id && (await rect(".piano-roll")) !== null,
  `${await clipsNow()} clip(s)`);

// ---- Copy and paste ---------------------------------------------------------------------------------
await setNotes([[60, 0, 1], [64, 1, 1]]); // as before (a note clipboard from an earlier run may have pasted)
await letter("a", CTRL);
await letter("c", CTRL);
await seekBeat(4);
await sleep(300);
// A seek from outside the UI (here the test; the AI and LabelMCP alike) while stopped: the
// engine sends a tick, so the editor's playhead shows it (it used to stay where it was).
const gridBox = await rect(".pr-grid");
const pxPerBeat = await app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.pr-grid')).getPropertyValue('--beat'))`);
const playheadX = (await rect(".pr-playhead"))?.left ?? -1;
check("a seek while stopped moves the editor's playhead", Math.abs(playheadX - (gridBox.left + 4 * pxPerBeat)) < 3,
  `at ${playheadX.toFixed(1)}, beat 4 is at ${(gridBox.left + 4 * pxPerBeat).toFixed(1)}`);
await letter("v", CTRL);
let notes = await notesNow();
check("Ctrl+C, Ctrl+V pastes the copied notes at the playhead", summary(notes) === "[[60,0,1],[64,1,1],[60,4,1],[64,5,1]]", summary(notes));
check("…and selects the pasted notes", (await selectedCount()) === 2, `${await selectedCount()} selected`);
await shot(app, "1-pasted");
await letter("z", CTRL);
check("one Ctrl+Z takes the whole paste away", (await notesNow()).length === 2);

// With the playhead outside the clip, a paste goes right after the copied notes.
await seekBeat(20);
await sleep(300);
await letter("v", CTRL);
notes = await notesNow();
check("with the playhead outside the clip, the paste goes right after the copied notes", summary(notes) === "[[60,0,1],[64,1,1],[60,2,1],[64,3,1]]", summary(notes));
await letter("v", CTRL);
notes = await notesNow();
check("…and a second paste follows the first, not on top of it", summary(notes) === "[[60,0,1],[64,1,1],[60,2,1],[64,3,1],[60,4,1],[64,5,1]]", summary(notes));
await letter("z", CTRL);
await letter("z", CTRL);

// ---- Duplicate ----------------------------------------------------------------------------------
await letter("a", CTRL);
await letter("d", CTRL);
notes = await notesNow();
check("Ctrl+D duplicates the selected notes right after them", summary(notes) === "[[60,0,1],[64,1,1],[60,2,1],[64,3,1]]", summary(notes));
check("…and the clip itself isn't duplicated", (await state()).tracks.find((x) => x.id === t.id).clips.length === 1);
await letter("z", CTRL);

// ---- Cut ----------------------------------------------------------------------------------------
await click((await rect('.piano-roll [data-note="1"]')).left + 6, (await rect('.piano-roll [data-note="1"]')).top + 6);
await letter("x", CTRL);
notes = await notesNow();
check("Ctrl+X removes the selected note", summary(notes) === "[[60,0,1]]", summary(notes));
await seekBeat(6);
await sleep(300);
await letter("v", CTRL);
notes = await notesNow();
check("…and Ctrl+V puts it back at the playhead", summary(notes) === "[[60,0,1],[64,6,1]]", summary(notes));

// ---- Split and join -----------------------------------------------------------------------------
await setNotes([[60, 0, 2], [67, 4, 2]]);
await letter("a", CTRL);
await seekBeat(1);
await sleep(300);
await letter("s");
notes = await notesNow();
check("S splits the selected notes at the playhead (only those it's inside)", summary(notes) === "[[60,0,1],[60,1,1],[67,4,2]]", summary(notes));
await letter("a", CTRL);
await letter("j");
notes = await notesNow();
check("J joins the selected notes of each pitch back into one", summary(notes) === "[[60,0,2],[67,4,2]]", summary(notes));
await letter("z", CTRL);
check("one Ctrl+Z undoes the join", (await notesNow()).length === 3);

await setNotes([[60, 0, 2]]);
await letter("a", CTRL);
await seekBeat(5);
await sleep(300);
await letter("s");
check("S with the playhead outside the notes changes nothing", summary(await notesNow()) === "[[60,0,2]]");

// ---- Quantize: strength and swing ---------------------------------------------------------------
const options = await rect(".pr-quantize-options");
check("Quantize has a strength and swing menu", options !== null);
const choose = async (label) => {
  await mouse("mousePressed", options.left + options.width / 2, options.top + options.height / 2, 1);
  await mouse("mouseReleased", options.left + options.width / 2, options.top + options.height / 2, 0);
  await sleep(250);
  const found = await app.evaluate(`(() => { const b = [...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.trim().endsWith(${JSON.stringify(label)})); b?.click(); return !!b; })()`);
  await sleep(250);
  return found;
};
// Open, for the screenshot, then closed with Escape.
await mouse("mousePressed", options.left + options.width / 2, options.top + options.height / 2, 1);
await mouse("mouseReleased", options.left + options.width / 2, options.top + options.height / 2, 0);
await sleep(300);
await shot(app, "2-quantize-menu");
await key("Escape", "Escape", 27);
check("…with strengths and swings to choose", (await choose("Strength 50%")) && (await choose("Swing 100%")));

// The grid at the editor's opening zoom is 1/16 (a quarter beat).
await setNotes([[60, 0.3, 0.2], [64, 0.55, 0.2]]);
await letter("a", CTRL);
await letter("q");
notes = await notesNow();
const swungOffBeat = 0.25 + 0.25 / 3;
check("Q at 50% strength, 100% swing: an off-beat 16th moves halfway toward its late line",
  close(notes[0].start, 0.3 + (swungOffBeat - 0.3) / 2) && close(notes[1].start, 0.55 + (0.5 - 0.55) / 2), summary(notes));

await choose("Strength 100%");
await choose("No swing");
await setNotes([[60, 0.3, 0.2]]);
await letter("a", CTRL);
await letter("q");
notes = await notesNow();
check("back to 100% and no swing: Q snaps onto the grid as before", summary(notes) === "[[60,0.25,0.25]]", summary(notes));

await key("Escape", "Escape", 27);
await key("Escape", "Escape", 27);
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
