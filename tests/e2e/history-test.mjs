// The undo history panel (arranging step 7a; Edit → Undo History…, Ctrl+Alt+Z): the song state's
// history lists every step by name, edit.jump goes back or forward several steps at once, and
// clicking a step in the panel jumps there.
// Usage: node history-test.mjs   (app running with the DevTools port)
import { connect, sleep, shot } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 3000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await fn()) return true;
  return false;
};
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
};
const mouse = (type, x, y, buttons) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount: 1 });

await app.send({ type: "project.new", discardChanges: true });
await sleep(300);
let s = await state();
check("a new song has no steps", s.history && s.history.undo.length === 0 && s.history.redo.length === 0, JSON.stringify(s.history));

for (const kind of ["audio", "instrument", "audio"]) await app.send({ type: "track.add", kind });
const first = (await state()).tracks[0].id;
await app.send({ type: "track.rename", id: first, name: "Lead" });
s = await state();
check("each edit is a step, oldest first", s.history.undo.length === 4 && s.history.undo[3].startsWith("Rename"), JSON.stringify(s.history.undo));

const back = await app.send({ type: "edit.jump", steps: -3 });
s = await state();
check("jumping back 3 steps undoes three at once", back.ok && s.tracks.length === 1 && s.history.undo.length === 1 && s.history.redo.length === 3,
  `${s.tracks.length} tracks, ${JSON.stringify(s.history)}`);
await app.send({ type: "edit.jump", steps: 2 });
s = await state();
check("jumping forward 2 redoes two", s.tracks.length === 3 && s.history.redo.length === 1, `${s.tracks.length} tracks`);
await app.send({ type: "edit.jump", steps: 9 });
s = await state();
check("jumping past the end stops at the newest step", s.tracks.length === 3 && s.history.redo.length === 0 && s.tracks[0].name === "Lead");

// The panel: Ctrl+Alt+Z opens it; clicking "Song opened" goes back to the start.
await key("z", "KeyZ", 90, 1 | 2); // Alt, Ctrl
check("Ctrl+Alt+Z opens the panel", await waitFor(async () => (await app.evaluate(`!!document.querySelector(".history-dialog")`)) === true));
const rows = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".history-step")].map(b => [b.textContent, b.dataset.state]))`).then(JSON.parse);
check("it lists the start and every step, the newest marked now", rows.length === 5 && rows[0][0] === "Song opened" && rows[4][1] === "current", JSON.stringify(rows));
await shot(app, "history-panel");
const start = await app.evaluate(`JSON.stringify(document.querySelector(".history-step").getBoundingClientRect())`).then(JSON.parse);
await mouse("mousePressed", start.x + 20, start.y + start.height / 2, 1);
await mouse("mouseReleased", start.x + 20, start.y + start.height / 2, 0);
check("clicking Song opened undoes everything", await waitFor(async () => (await state()).tracks.length === 0));
const after = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".history-step")].map(b => b.dataset.state))`).then(JSON.parse);
check("…the panel stays open and shows every step undone", after[0] === "current" && after.slice(1).every((x) => x === "undone"), JSON.stringify(after));
// A double-click (both clicks before the list updates) lands on the step clicked, not past it.
await app.evaluate(`(() => { const b = document.querySelectorAll(".history-step")[2]; b.click(); b.click(); return true; })()`);
await waitFor(async () => (await state()).tracks.length > 0);
await sleep(500);
s = await state();
check("double-clicking a step goes to it, not past it", s.tracks.length === 2 && s.history.undo.length === 2 && s.history.redo.length === 2,
  `${s.tracks.length} tracks, ${JSON.stringify(s.history)}`);

await app.evaluate(`[...document.querySelectorAll(".history-dialog button")].find(b => b.textContent === "Close").click(); true`);
await app.send({ type: "track.add", kind: "audio" });
s = await state();
check("a new edit after going back replaces the undone steps", s.history.undo.length === 3 && s.history.redo.length === 0, JSON.stringify(s.history));

await app.send({ type: "project.new", discardChanges: true });
// Song notes (File → Song Notes…): what's typed is kept however the window closes, as one step.
const steps = (await state()).history.undo.length;
const openNotes = async () => {
  const at = JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll(".menus button")].find((b) => b.textContent === "File").getBoundingClientRect())`));
  await mouse("mousePressed", at.x + at.width / 2, at.y + at.height / 2, 1);
  await mouse("mouseReleased", at.x + at.width / 2, at.y + at.height / 2, 0);
  await waitFor(() => app.evaluate(`!!document.querySelector("[role=menuitem]")`));
  await app.evaluate(`[...document.querySelectorAll("[role=menuitem]")].find((b) => b.textContent.startsWith("Song Notes")).click()`);
  return waitFor(() => app.evaluate(`document.activeElement === document.querySelector(".song-notes[open] textarea")`));
};
check("File → Song Notes… opens with the text ready to type in", await openNotes());
await app.call("Input.insertText", { text: "Verse: Am F" });
check("what's typed is kept after a pause", await waitFor(async () => (await state()).notes === "Verse: Am F"));
await app.call("Input.insertText", { text: " C G" });
await shot(app, "history-song-notes");
await key("Escape", "Escape", 27);
check("…and when the window is closed at once", await waitFor(async () => (await state()).notes === "Verse: Am F C G"), JSON.stringify((await state()).notes));
s = await state();
check("it's one undo step", s.history.undo.length === steps + 1 && s.undoName === "Edit Song Notes", JSON.stringify(s.history.undo));
await openNotes();
check("opened again, the text is there", (await app.evaluate(`document.querySelector(".song-notes[open] textarea").value`)) === "Verse: Am F C G");
await key("Escape", "Escape", 27);
await sleep(300);
check("closed without a change, there's no new step", (await state()).history.undo.length === steps + 1);
await app.send({ type: "edit.undo" });
check("Undo takes it back", (await state()).notes === "");

app.close();
