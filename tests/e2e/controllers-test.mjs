// Controller lanes under the piano roll (arranging step 6b): mod wheel, expression, sustain,
// pitch bend and any CC, drawn on instrument clips, one undo step each.
// Usage: node controllers-test.mjs   (expects the app already running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const mouse = (type, x, y, buttons, clickCount = 1, modifiers = 0, button = "left") =>
  app.call("Input.dispatchMouseEvent", { type, x, y, button, buttons, clickCount, modifiers });
const click = async (x, y, clickCount = 1) => { await mouse("mousePressed", x, y, 1, clickCount); await mouse("mouseReleased", x, y, 0, clickCount); await sleep(250); };
const ALT = 1;
const CTRL = 2;
async function drag(x1, y1, x2, y2, modifiers = 0) {
  await mouse("mousePressed", x1, y1, 1, 1, modifiers);
  for (let i = 1; i <= 12; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 12, y1 + ((y2 - y1) * i) / 12, 1, 1, modifiers);
  await mouse("mouseReleased", x2, y2, 0, 1, modifiers);
  await sleep(400);
}
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(350);
};
const tab = (name) =>
  app.evaluate(`(() => { const b = [...document.querySelectorAll('.pr-lane-tabs [role=tab]')].find(b => b.textContent.trim() === ${JSON.stringify(name)}); b?.click(); return !!b; })()`);
const tabHasEvents = (name) =>
  app.evaluate(`[...document.querySelectorAll('.pr-lane-tabs [role=tab]')].find(b => b.textContent.trim() === ${JSON.stringify(name)})?.dataset.hasEvents === "true"`);

await app.send({ type: "project.new", discardChanges: true });
await sleep(300);
const bpm = (await state()).bpm;
const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: (8 * 60) / bpm });
await app.send({ type: "clip.setNotes", id: c.id, notes: [{ pitch: 60, start: 0, length: 4, velocity: 100 }] });
const lanes = async () => (await state()).tracks.find((x) => x.id === t.id).clips[0].controllers ?? {};

let clipBox = null;
for (let i = 0; i < 50 && !clipBox; i++) {
  await sleep(100);
  clipBox = await rect(`[data-clip-id="${c.id}"]`);
}
await click(clipBox.left + 40, clipBox.top + 40, 2);
await sleep(500);

const tabs = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.pr-lane-tabs [role=tab]')].map(b => b.textContent.trim()))`).then(JSON.parse);
check("an instrument clip's editor has Velocity and the controller lanes as tabs", tabs.join("|") === "Velocity|Mod wheel|Expression|Sustain|Pitch bend", tabs.join(" | "));

// ---- Draw the mod wheel ---------------------------------------------------------------------------
await tab("Mod wheel");
await sleep(300);
let lane = await rect('.pr-lane-track[data-lane="cc1"]');
check("Mod wheel shows its lane", lane !== null);
const pxPerBeat = await app.evaluate(`parseFloat(getComputedStyle(document.querySelector('.pr-grid')).getPropertyValue('--beat'))`);
const xOf = (r, beat) => r.left + beat * pxPerBeat;
// High (near the top) from beat 0 to beat 1.9: on the 1/16 grid, events from 0 up to 1.75, then back to rest (0) at 2.
await drag(xOf(lane, 0) + 1, lane.top + 8, xOf(lane, 1.9), lane.top + 8);
let cc1 = (await lanes()).cc1 ?? [];
const values = cc1.filter((_, i) => i % 2 === 1);
const beats = cc1.filter((_, i) => i % 2 === 0);
check("dragging draws mod wheel events high, from the stroke's start", beats[0] === 0 && values[0] > 110, JSON.stringify(cc1));
check("…and the lane goes back to rest where the stroke ends", beats.at(-1) === 2 && values.at(-1) === 0, JSON.stringify(cc1));
check("the Mod wheel tab shows it has events", await tabHasEvents("Mod wheel"));
await shot(app, "1-mod-wheel");

await key("z", "KeyZ", 90, CTRL);
check("one Ctrl+Z takes the stroke away", !(await lanes()).cc1);
await key("y", "KeyY", 89, CTRL);
check("Ctrl+Y brings it back", ((await lanes()).cc1 ?? []).length === cc1.length);

// Alt-drag erases part of it.
lane = await rect('.pr-lane-track[data-lane="cc1"]');
await drag(xOf(lane, 0.9), lane.top + 40, xOf(lane, 2.1), lane.top + 40, ALT);
cc1 = (await lanes()).cc1 ?? [];
check("Alt-drag erases the events it crosses", cc1.length > 0 && cc1.filter((_, i) => i % 2 === 0).every((b) => b < 0.9), JSON.stringify(cc1));

// ---- Pitch bend: up, then back to centre ----------------------------------------------------------
await tab("Pitch bend");
await sleep(300);
lane = await rect('.pr-lane-track[data-lane="pitchBend"]');
await drag(xOf(lane, 1) + 1, lane.top + 6, xOf(lane, 1.4), lane.top + 6);
const bend = (await lanes()).pitchBend ?? [];
check("pitch bend draws up to the top", bend[1] > 8000 && bend[0] === 1, JSON.stringify(bend));
check("…and comes back to the centre after the stroke", bend.at(-1) === 0, JSON.stringify(bend));
check("the other lanes are left alone", ((await lanes()).cc1 ?? []).length === cc1.length);

// ---- Editing notes keeps the lanes -------------------------------------------------------------------
const lanesBefore = JSON.stringify(await lanes());
const g = await rect(".pr-grid");
const noteBox = await rect('.piano-roll [data-note="0"]');
await mouse("mousePressed", noteBox.left + 10, noteBox.top + 5, 1);
for (let i = 1; i <= 6; i++) await mouse("mouseMoved", noteBox.left + 10, noteBox.top + 5 - i * 7, 1);
await mouse("mouseReleased", noteBox.left + 10, noteBox.top + 5 - 42, 0);
await sleep(400);
const movedNote = (await state()).tracks.find((x) => x.id === t.id).clips[0].notes[0];
check("moving a note keeps every controller lane", movedNote.pitch !== 60 && JSON.stringify(await lanes()) === lanesBefore, `pitch ${movedNote.pitch}; ${JSON.stringify(await lanes())}`);
void g;

// ---- More lanes: from the menu, and any CC number --------------------------------------------------
const more = await rect(".pr-lane-more");
await mouse("mousePressed", more.left + 8, more.top + 6, 1);
await mouse("mouseReleased", more.left + 8, more.top + 6, 0);
await sleep(300);
await shot(app, "2-more-lanes");
const picked = await app.evaluate(`(() => { const b = [...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.includes("CC 74 Brightness")); b?.click(); return !!b; })()`);
await sleep(300);
check("More ▾ offers named CCs, and picking one adds its tab", picked && (await rect('.pr-lane-track[data-lane="cc74"]')) !== null);

const moreNow = await rect(".pr-lane-more"); // the new tab moved it along
await mouse("mousePressed", moreNow.left + 8, moreNow.top + 6, 1);
await mouse("mouseReleased", moreNow.left + 8, moreNow.top + 6, 0);
await sleep(300);
await app.evaluate(`[...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.includes("Other CC number"))?.click(); true`);
await sleep(300);
await app.call("Input.insertText", { text: "20" });
await key("Enter", "Enter", 13);
check("Other CC number… opens any CC (20)", (await rect('.pr-lane-track[data-lane="cc20"]')) !== null);

// ---- Kept with the song -------------------------------------------------------------------------
await key("Escape", "Escape", 27);
await key("Escape", "Escape", 27);
const saved = await lanes();
check("the clip's state lists its lanes", Object.keys(saved).sort().join(",") === "cc1,pitchBend", Object.keys(saved).join(","));

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
