import { fileURLToPath } from "node:url";
// Drives the arrange view with real input events, reading positions from the live page
// (so window size, zoom and scroll don't matter). Starts a fresh song with two clips.
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";
const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;

// Fresh song: Drums 0–4 s on track 1, Chord 2–8 s on track 2.
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Drums.wav"), path.join(scratch, "media", "Chord.wav")], start: 0 });
let s = await state();
await app.send({ type: "clip.move", id: s.tracks[1].clips[0].id, start: 2 });
await app.evaluate("document.querySelector('.arrange').scrollTo(0, 0), true");
await sleep(400);

const rect = (sel) => app.evaluate(`JSON.stringify(document.querySelector(${JSON.stringify(sel)}).getBoundingClientRect())`).then(JSON.parse);
const clipRect = (id) => rect(`[data-clip-id="${id}"]`);
const mouse = (type, x, y, buttons) => app.call("Input.dispatchMouseEvent", { type, x, y, button: "left", buttons, clickCount: 1 });
async function drag(x1, y1, x2, y2) {
  await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x: x1, y: y1, buttons: 0 });
  await mouse("mousePressed", x1, y1, 1);
  for (let i = 1; i <= 8; i++) await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x: x1 + ((x2 - x1) * i) / 8, y: y1 + ((y2 - y1) * i) / 8, button: "left", buttons: 1 });
  await mouse("mouseReleased", x2, y2, 0);
  await sleep(300);
}
async function click(x, y) { await mouse("mousePressed", x, y, 1); await mouse("mouseReleased", x, y, 0); await sleep(200); }
async function key(keyName, code, modifiers = 0, vk) {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: keyName, code, modifiers, windowsVirtualKeyCode: vk });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: keyName, code, modifiers, windowsVirtualKeyCode: vk });
  await sleep(300);
}

s = await state();
const drumsId = s.tracks[0].clips[0].id;
const chordId = s.tracks[1].clips[0].id;
let chord = await clipRect(chordId);
const pps = chord.width / 6;
const laneHeight = (await clipRect(drumsId)).height + 7;
const ruler = await rect(".ruler");
const xAt = (t) => ruler.left + t * pps;
console.log(`zoom ${pps.toFixed(1)} px/s, lane ${laneHeight}px`);

// 1. Move the chord right by 2.07 s; it should land on the grid (half-beat or coarser), not at 4.07.
await drag(chord.left + 30, chord.top + 40, chord.left + 30 + 2.07 * pps, chord.top + 40);
s = await state();
const start1 = s.tracks[1].clips[0]?.start;
check("drag moves a clip and snaps to the grid", Math.abs(start1 - 4.07) > 1e-6 && Math.abs((start1 / 0.25) - Math.round(start1 / 0.25)) < 1e-9 && Math.abs(start1 - 4.07) < 0.3, `start=${start1}`);

// 2. Drag it up onto the Drums track.
chord = await clipRect(chordId);
await drag(chord.left + 30, chord.top + 40, chord.left + 30, chord.top + 40 - laneHeight);
s = await state();
check("drag between tracks", s.tracks[0].clips.some((c) => c.id === chordId) && s.tracks[1].clips.length === 0,
      `track1=${s.tracks[0].clips.length} clips, track2=${s.tracks[1].clips.length}`);

// 3. Trim the drums' right edge back by one second (snaps to 3 s).
let drums = await clipRect(drumsId);
await drag(drums.right - 2, drums.top + 40, drums.right - 2 - pps, drums.top + 40);
s = await state();
const d = s.tracks[0].clips.find((c) => c.id === drumsId);
check("trim the right edge", Math.abs(d?.length - 3) < 1e-9, `length=${d?.length}`);

// 4. Click the ruler at 1 s, select the drums, press S.
await click(xAt(1), ruler.top + ruler.height / 2);
drums = await clipRect(drumsId);
await click(drums.left + drums.width * 0.75, drums.top + 40);
await key("s", "KeyS", 0, 83);
s = await state();
const parts = s.tracks[0].clips.filter((c) => c.name.startsWith("Drums"));
check("S splits the selected clip at the playhead", parts.length === 2 && parts.some((c) => Math.abs(c.start - 1) < 1e-9),
      parts.map((c) => `${c.start}+${c.length}`).join(", "));

// 5. Delete, then undo.
const before = s.tracks[0].clips.length;
await key("Delete", "Delete", 0, 46);
s = await state();
check("Delete removes the selected clip", s.tracks[0].clips.length === before - 1);
await key("z", "KeyZ", 2, 90);
s = await state();
check("Ctrl+Z brings it back", s.tracks[0].clips.length === before);

// 6. Drop a WAV below the tracks at 2 s: a new track (exercises the JUCE patch).
const footer = await rect(".arrange-footer");
const data = { items: [], files: [path.join(scratch, "media", "Drums.wav")], dragOperationsMask: 1 };
const tracksBefore = s.tracks.length;
// Dropping a file from another app can only be simulated through WebView2's DevTools: on Linux
// the same file is imported instead, so the steps after this one see the same song.
if (process.platform === "win32")
  for (const type of ["dragEnter", "dragOver", "drop"])
    await app.call("Input.dispatchDragEvent", { type, x: xAt(2), y: footer.top + 30, data });
else
  await app.send({ type: "project.import", paths: data.files, start: 2 });
// The file is copied into the song in the background; wait for its track.
for (let i = 0; i < 50 && (s = await state()).tracks.length === tracksBefore; i++) await sleep(100);
if (process.platform === "win32")
  check("dropping a WAV adds a track at the drop point", s.tracks.length === tracksBefore + 1 && Math.abs(s.tracks.at(-1).clips[0]?.start - 2) < 1e-9,
        `tracks=${s.tracks.length} start=${s.tracks.at(-1)?.clips[0]?.start}`);
else
  console.log("SKIP  dropping a WAV adds a track (no way to drop a file from another app on Linux)");

// 7. Space plays and stops.
await key(" ", "Space", 0, 32);
await sleep(600);
const playing = await app.evaluate("document.querySelector('.play-button').getAttribute('aria-pressed')");
await key(" ", "Space", 0, 32);
check("Space toggles playback", playing === "true");

await app.screenshot(path.join(scratch, "arrange2.png"));
console.log(app.logs.filter((l) => /error|EXCEPTION|warn/i.test(l)).join("\n") || "(no page errors)");
app.close();
