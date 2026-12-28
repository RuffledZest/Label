// Work that is still on its way into the song isn't lost by saving, closing or opening: a recording under
// way, and files still being copied in. Records MIDI only (no microphone).
// Usage: node keep-work-test.mjs   (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";

const work = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "keep-work");
fs.rmSync(work, { recursive: true, force: true });
fs.mkdirSync(work, { recursive: true });
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 10000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await test()) return true;
  return false;
};

// ---- A recording into a saved song ---------------------------------------------------------------
const song = path.join(work, "Recorded.label");
await app.send({ type: "project.new", discardChanges: true });
const track = (await app.send({ type: "track.add", kind: "instrument", preset: "keys" })).id;
await app.send({ type: "track.setArm", id: track, on: true });
const saved = await app.send({ type: "project.saveAs", path: song });
check("the song is saved", saved.ok, saved.error);
await sleep(1000); // no update of the window is on its way that would tell it by chance
const started = await app.send({ type: "transport.record" });
check("a MIDI recording starts", started.ok && started.recording, JSON.stringify(started));
check("...and the window shows it", await waitFor(() => app.evaluate(`document.querySelector(".status-doing")?.dataset.recording === "true"`), 2000));
await sleep(500);
await app.send({ type: "midi.note", note: 64, velocity: 0.8 });
await sleep(300);
await app.send({ type: "midi.note", note: 64, velocity: 0 });

const as = await app.send({ type: "project.saveAs", path: path.join(work, "Elsewhere.label") });
check("Save As waits for the recording to end", !as.ok && /Stop recording/.test(as.error), JSON.stringify(as));
const other = await app.send({ type: "project.new" });
check("a new song asks first, though nothing else changed", !other.ok && other.code === "unsaved", JSON.stringify(other));
check("...and it is still recording", (await state()).recording === true);

// File > New, and Save in the question: the take is in the song.
for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: "n", code: "KeyN", windowsVirtualKeyCode: 78, modifiers: 2 });
const save = `[...(document.querySelector("dialog[open]")?.querySelectorAll("button") ?? [])].find((b) => b.textContent.trim() === "Save")`;
if (await waitFor(() => app.evaluate(`!!${save}`), 4000)) {
  await app.evaluate(`${save}.click(); true`);
  check("Save goes on to the new song", await waitFor(async () => (await state()).tracks.length === 0));
} else check("Ctrl+N asks", false);
await app.send({ type: "project.open", path: song, discardChanges: true });
const clips = (await state()).tracks[0]?.clips ?? [];
check("the saved song has the take", clips.length === 1 && clips[0].notes?.some((n) => n.pitch === 64), JSON.stringify(clips.map((c) => c.notes)));

// ---- Files still being copied --------------------------------------------------------------------
// A WAV big enough to take a moment: 700 MB of silence.
const big = path.join(work, "Long.wav");
const frames = 175_000_000;
const head = Buffer.alloc(44);
head.write("RIFF", 0); head.writeUInt32LE(36 + frames * 4, 4); head.write("WAVEfmt ", 8); head.writeUInt32LE(16, 16);
head.writeUInt16LE(1, 20); head.writeUInt16LE(2, 22); head.writeUInt32LE(48000, 24); head.writeUInt32LE(192000, 28);
head.writeUInt16LE(4, 32); head.writeUInt16LE(16, 34); head.write("data", 36); head.writeUInt32LE(frames * 4, 40);
fs.writeFileSync(big, head);
fs.truncateSync(big, 44 + frames * 4);

await app.send({ type: "project.new", discardChanges: true });
const target = path.join(work, "Big.label");
let placed = null;
void app.send({ type: "project.import", paths: [big], start: 0 }).then((r) => (placed = r));
const early = await app.send({ type: "project.saveAs", path: target });
const wasEarly = placed === null;
check("Save As says the file is still being copied", !wasEarly || (!early.ok && /still being copied/.test(early.error)), `${wasEarly ? "" : "(the copy was done already) "}${JSON.stringify(early)}`);
check("the file arrives", await waitFor(() => placed !== null, 60000) && placed.ok, JSON.stringify(placed));
const late = await app.send({ type: "project.saveAs", path: target });
check("then Save As works", late.ok, JSON.stringify(late));
const clip = (await state()).tracks[0]?.clips[0];
check("...with the audio", clip && !clip.missing && fs.statSync(path.join(target, "audio", "Long.wav")).size === fs.statSync(big).size);

await app.send({ type: "project.new", discardChanges: true });
await sleep(500);
fs.rmSync(work, { recursive: true, force: true, maxRetries: 10, retryDelay: 300 });
app.close();
