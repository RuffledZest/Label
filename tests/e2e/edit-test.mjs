import { fileURLToPath } from "node:url";
// Clipboard (cut/copy/paste/duplicate), menus, and opening songs by drop and command line.
// Usage: node edit-test.mjs <exe>   (expects the app already running with the DevTools port)
import { spawn } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const exe = process.argv[2];
const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const mouse = (type, x, y, buttons) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount: 1 });
const click = async (x, y) => { await mouse("mousePressed", x, y, 1); await mouse("mouseReleased", x, y, 0); await sleep(200); };
const key = async (k, code, vk, modifiers = 0) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers });
  await sleep(350);
};
const CTRL = 2;
const rectOf = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const clipsOn = (s, i) => s.tracks[i].clips.map((c) => c.start).sort((a, b) => a - b);

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Drums.wav")], start: 0 });
let s = await state();
const drumsId = s.tracks[0].clips[0].id;

// Copy, move the playhead to 8 s, paste.
const r = await rectOf(`[data-clip-id="${drumsId}"]`);
await click(r.left + r.width / 2, r.top + 40);
await key("c", "KeyC", 67, CTRL);
s = await state();
check("Ctrl+C puts the clip on the clipboard", s.canPaste === true);
await app.send({ type: "transport.seek", time: 8 });
await app.evaluate("true");
// The UI's playhead estimate follows the seek it sent; set it via a ruler click instead of a raw command.
const ruler = await rectOf(".ruler");
const pps = r.width / 4;
await click(ruler.left + 8 * pps, ruler.top + ruler.height / 2);
await key("v", "KeyV", 86, CTRL);
s = await state();
check("Ctrl+V pastes at the playhead on the same track", JSON.stringify(clipsOn(s, 0)) === "[0,8]", JSON.stringify(clipsOn(s, 0)));

// The pasted clip is now selected: duplicate puts a copy right after it.
await key("d", "KeyD", 68, CTRL);
s = await state();
check("Ctrl+D duplicates right after the clip", JSON.stringify(clipsOn(s, 0)) === "[0,8,12]", JSON.stringify(clipsOn(s, 0)));

// Cut the selected (duplicate) and paste it back at 14 s (kept on screen at the default zoom).
await key("x", "KeyX", 88, CTRL);
s = await state();
check("Ctrl+X removes the clip", JSON.stringify(clipsOn(s, 0)) === "[0,8]", JSON.stringify(clipsOn(s, 0)));
await click(ruler.left + 14 * pps, ruler.top + ruler.height / 2);
await key("v", "KeyV", 86, CTRL);
s = await state();
check("a cut clip can still be pasted", JSON.stringify(clipsOn(s, 0)) === "[0,8,14]", JSON.stringify(clipsOn(s, 0)));

// Edit menu with the mouse: open it, choose Duplicate.
const editButton = await app.evaluate(`JSON.stringify([...document.querySelectorAll('.menu-button')].find(b => b.textContent === 'Edit').getBoundingClientRect())`).then(JSON.parse);
await click(editButton.left + 10, editButton.top + 10);
const menuOpen = await app.evaluate("document.querySelector('[role=menu]') !== null");
check("Edit menu opens", menuOpen);
const dup = await app.evaluate(`JSON.stringify([...document.querySelectorAll('[role=menuitem]')].find(b => b.textContent.startsWith('Duplicate')).getBoundingClientRect())`).then(JSON.parse);
await click(dup.left + 20, dup.top + 10);
s = await state();
check("choosing Duplicate from the menu works", clipsOn(s, 0).length === 4 && (await app.evaluate("document.querySelector('[role=menu]') === null")),
      JSON.stringify(clipsOn(s, 0)));

// Keyboard: Escape closes the menu.
await click(editButton.left + 10, editButton.top + 10);
await key("Escape", "Escape", 27);
check("Escape closes the menu", await app.evaluate("document.querySelector('[role=menu]') === null"));

// Save, start a new song, then drop the saved .label folder onto the window: it opens.
const bundle = path.join(scratch, "Drop Me.label");
fs.rmSync(bundle, { recursive: true, force: true });
check("save as", (await app.send({ type: "project.saveAs", path: bundle })).ok);
await app.send({ type: "project.new" });
const arrange = await rectOf(".arrange");
const data = { items: [], files: [bundle], dragOperationsMask: 1 };
if (process.platform === "win32") {
  for (const type of ["dragEnter", "dragOver", "drop"])
    await app.call("Input.dispatchDragEvent", { type, x: arrange.left + 400, y: arrange.top + 200, data });
  await sleep(1000);
  s = await state();
  check("dropping a .label folder opens the song", s.name === "Drop Me" && s.tracks[0]?.clips.length === 4, `name=${s.name}`);
} else {
  console.log("SKIP  dropping a .label folder opens the song (no way to drop a file from another app on Linux)");
}

// Audio tracks are numbered among themselves, and a number comes back once its track is gone.
await app.send({ type: "project.new", discardChanges: true });
for (const kind of ["instrument", "instrument"]) await app.send({ type: "track.add", kind });
const names = async () => (await state()).tracks.map((t) => t.name).filter((n) => /^Audio /.test(n)).join(", ");
const firstAudio = await app.send({ type: "track.add", kind: "audio" });
await app.send({ type: "track.add", kind: "audio" });
check("audio tracks are Audio 1 and 2 after two instruments", (await names()) === "Audio 1, Audio 2", await names());
await app.send({ type: "track.delete", id: firstAudio.id });
await app.send({ type: "track.add", kind: "audio" });
check("no two audio tracks have one name after a delete", (await names()).split(", ").sort().join() === "Audio 1,Audio 2", await names());
await app.send({ type: "project.new", discardChanges: true });

// Second launch with a song path: the running app opens it (Label is single-instance).
await app.send({ type: "project.new" });
spawn(exe, [bundle], { detached: true, stdio: "ignore" }).unref();
await sleep(3000);
s = await state();
check("Label.exe \"<song>.label\" opens it in the running app", s.name === "Drop Me", `name=${s.name}`);

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
