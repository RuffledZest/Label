// Voices whose folder moved: choosing one where it is now finds the song's others. Uses the test
// voice that vocal-test makes.
import { fileURLToPath } from "node:url";
import fs from "node:fs";
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const voice = path.join(scratch, "voice", "Label Test Voice");
const folder = path.join(scratch, "moved-voices");
const before = path.join(folder, "Before"), after = path.join(folder, "After");
const song = path.join(folder, "Moved.label");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 10000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};

fs.rmSync(folder, { recursive: true, force: true });
for (const name of ["Lead", "Choir"]) fs.cpSync(voice, path.join(before, name), { recursive: true });

// Two tracks with Lead (one of them with a clip of its own voice, Choir), and one with Choir.
await app.send({ type: "project.new", discardChanges: true });
const tracks = [];
for (const name of ["Lead", "Lead", "Choir"]) {
  const { id } = await app.send({ type: "track.add", kind: "vocal" });
  await app.send({ type: "vocal.setVoice", trackId: id, path: path.join(before, name) });
  const clip = await app.send({ type: "clip.addMidi", trackId: id, start: 0, length: 2 });
  await app.send({ type: "clip.setNotes", id: clip.id, action: "Notes", notes: [{ pitch: 60, start: 0, length: 2, velocity: 100, lyric: "ら" }] });
  tracks.push({ id, clip: clip.id });
}
await app.send({ type: "clip.setVoice", id: tracks[1].clip, path: path.join(before, "Choir") });
const saved = await app.send({ type: "project.saveAs", path: song });
check("the song is saved", saved.ok, saved.error);
await waitFor(async () => (await state()).tracks.every((t) => t.vocal.rendered === t.vocal.phrases), 30000);

// The folder moves; Label knows Lead in its new place (from another song).
await app.send({ type: "project.new", discardChanges: true });
let moved = false;
for (let i = 0; i < 40 && !moved; i++) {
  try { fs.renameSync(before, after); moved = true; } catch { await sleep(250); }
}
check("the voices' folder is moved", moved);
const other = await app.send({ type: "track.add", kind: "vocal" });
const once = await app.send({ type: "vocal.setVoice", trackId: other.id, path: path.join(after, "Lead") });
check("a voice chosen on a new track finds nothing else", once.ok && once.also === undefined, JSON.stringify(once));

await app.send({ type: "project.open", path: song, discardChanges: true });
const errors = async () => (await state()).tracks.map((t) => !!t.vocal.voice?.error);
check("every voice of the song is missing", await waitFor(async () => JSON.stringify(await errors()) === "[true,true,true]"), JSON.stringify(await errors()));
await sleep(300);
await shot(app, "moved-voices-before");

// From the first track's own menu, as a user would.
const name = `document.querySelector('.track-header .track-voice-name')`;
check("the track says so", await app.evaluate(`${name}?.textContent.includes("not found")`), await app.evaluate(`${name}?.textContent`));
await app.evaluate(`${name}.click()`);
const items = () => app.evaluate(`JSON.stringify([...document.querySelectorAll('[role^=menuitem]')].map((b) => b.textContent.trim()))`).then(JSON.parse);
await waitFor(async () => (await items()).length > 1);
const entry = (await items()).find((t) => t.includes("(After)")) ?? "";
check("its menu lists the voice where it is now", entry !== "", JSON.stringify(await items()));
await app.evaluate(`[...document.querySelectorAll('[role^=menuitem]')].find((b) => b.textContent.trim() === ${JSON.stringify(entry)})?.click()`);
check("choosing it brings back every track's voice", await waitFor(async () => JSON.stringify(await errors()) === "[false,false,false]"), JSON.stringify(await errors()));
const s = await state();
const at = (p) => path.relative(after, p);
check("each its own", s.tracks.map((t) => at(t.vocal.voice.path)).join() === "Lead,Lead,Choir" && at(s.tracks[1].clips[0].voice.path) === "Choir",
  s.tracks.map((t) => t.vocal.voice.path).join());
check("the window says how many", await waitFor(() => app.evaluate(`document.body.textContent.includes("Label found this song's moved voices: 3 more tracks and clips sing again.")`), 4000));
check("they sing", await waitFor(async () => (await state()).tracks.every((t) => t.vocal.phrases > 0 && t.vocal.rendered === t.vocal.phrases && t.vocal.silent?.length !== 1), 30000));
await shot(app, "moved-voices-after");
await app.send({ type: "edit.undo" });
check("one undo takes it all back", JSON.stringify(await errors()) === "[true,true,true]", JSON.stringify(await errors()));
await app.send({ type: "project.new", discardChanges: true });
app.close();
