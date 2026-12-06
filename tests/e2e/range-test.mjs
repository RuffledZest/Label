// The ruler range (the strip along the top of the ruler): drag to make one, click to loop, and the
// three ways to remove it (the × on hover, double-click, Delete), each of them undoable, as is
// making and moving it. The owner found a range made by mistake couldn't be removed or undone.
// Usage: node range-test.mjs   (expects the app already running with the DevTools port)
import { connect, sleep } from "./cdp.mjs";

const app = await connect();
let failed = 0;
const check = (label, cond, extra = "") => {
  if (!cond) failed++;
  console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
};
const state = async () => (await app.send({ type: "project.state" })).state;
const mouse = (type, x, y, buttons, clickCount = 1) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount });
const click = async (x, y) => { await mouse("mousePressed", x, y, 1); await mouse("mouseReleased", x, y, 0); };
const doubleClick = async (x, y) => {
  // As a real mouse does it: two presses, the second with clickCount 2.
  await mouse("mousePressed", x, y, 1, 1); await mouse("mouseReleased", x, y, 0, 1);
  await mouse("mousePressed", x, y, 1, 2); await mouse("mouseReleased", x, y, 0, 2);
};
async function drag(x1, y1, x2, y2) {
  await mouse("mousePressed", x1, y1, 1);
  for (let i = 1; i <= 8; i++) await mouse("mouseMoved", x1 + ((x2 - x1) * i) / 8, y1 + ((y2 - y1) * i) / 8, 1);
  await mouse("mouseReleased", x2, y2, 0);
}
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
};
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const waitFor = async (fn, ms = 3000) => {
  for (let t = 0; t < ms; t += 50) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};
const near = (a, b, tolerance = 0.13) => Math.abs(a - b) < tolerance;
const hasRange = async () => (await state()).range !== null;
const noRange = async () => (await state()).range === null;

await app.send({ type: "project.new", discardChanges: true });
await sleep(400);
let s = await state();
const strip = await rectOf(".range-strip");
const endMarker = await rectOf(".end-marker");
const pps = (endMarker.x - strip.x) / s.end; // pixels per second on the ruler
const y = strip.y + strip.height / 2;
const at = (seconds) => strip.x + seconds * pps;
// Bar lines (a bar is 2 s at 120 bpm in 4/4), so the grid's snapping lands on them at any zoom: a
// zoomed-out view snaps to whole bars.
const makeRange = async () => {
  await drag(at(2), y, at(6), y);
  await waitFor(hasRange);
};

// ---- Making one, and clicking it ---------------------------------------------------------
await makeRange();
s = await state();
check("dragging along the ruler's top strip makes a range", s.range && near(s.range.start, 2) && near(s.range.end, 6), JSON.stringify(s.range));
const loopBefore = s.loop;
await click(at(4), y);
check("a click on the range turns looping on or off (after a moment, in case it's a double-click)",
  await waitFor(async () => (await state()).loop === !loopBefore), `loop was ${loopBefore}`);

await app.send({ type: "edit.undo" });
check("undo takes back making the range", await waitFor(noRange));
await app.send({ type: "edit.redo" });
check("redo brings it back", await waitFor(hasRange));

// ---- The × ----------------------------------------------------------------------------------
await mouse("mouseMoved", at(4), y, 0); // hover: the × shows
await sleep(200);
const button = await rectOf(".range-remove");
check("hovering the range shows a × to remove it", button !== null && (await app.evaluate("getComputedStyle(document.querySelector('.range-remove')).opacity")) === "1");
if (button) await click(button.x + button.width / 2, button.y + button.height / 2);
check("the × removes the range", await waitFor(noRange));
await app.send({ type: "edit.undo" });
check("undo brings a removed range back", await waitFor(hasRange));
s = await state();
check("…where it was", s.range && near(s.range.start, 2) && near(s.range.end, 6), JSON.stringify(s.range));

// ---- Double-click -------------------------------------------------------------------------
const loopNow = (await state()).loop;
await doubleClick(at(4), y);
check("double-clicking the range removes it", await waitFor(noRange));
await sleep(500);
check("…without toggling looping on the way", (await state()).loop === loopNow);

// ---- Delete -------------------------------------------------------------------------------
await app.send({ type: "edit.undo" });
await waitFor(hasRange);
await app.evaluate("document.querySelector('.range').focus()");
await key("Delete", "Delete", 46);
check("Delete removes the focused range", await waitFor(noRange));

// ---- Nothing to remove makes no undo step -------------------------------------------------
await makeRange();
await app.send({ type: "transport.setRange" });
await waitFor(noRange);
await app.send({ type: "transport.setRange" }); // removing again: nothing there
await app.send({ type: "edit.undo" });
check("removing a range that isn't there adds no undo step (one undo restores the real removal)", await waitFor(hasRange));

await app.send({ type: "project.new", discardChanges: true });
app.close?.();
process.exit(failed ? 1 : 0);
