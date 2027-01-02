// A clip copied in one song and pasted in another brings its audio along: from a song never saved (whose
// folder goes when another opens), and from a saved one.
// Usage: node paste-songs-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "paste-songs");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const clips = async () => (await app.send({ type: "project.state" })).state.tracks.flatMap((t) => t.clips);
const waitFor = async (test, ms = 8000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};

fs.rmSync(scratch, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });
const tone = (name, hz) => {
  const n = 48000, b = Buffer.alloc(44 + n * 2), file = path.join(scratch, `${name}.wav`);
  b.write("RIFF", 0); b.writeUInt32LE(36 + n * 2, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22);
  b.writeUInt32LE(48000, 24); b.writeUInt32LE(96000, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(n * 2, 40);
  for (let i = 0; i < n; i++) b.writeInt16LE(Math.round(9000 * Math.sin((2 * Math.PI * hz * i) / 48000)), 44 + i * 2);
  fs.writeFileSync(file, b);
  return file;
};
const [guitar, bass] = [tone("Guitar", 330), tone("Bass", 110)];
/** Pastes, saves the song as `name`, and says what of the clip and its file is there. */
const pasteInto = async (name) => {
  const reply = await app.send({ type: "clip.paste" });
  await sleep(300);
  const clip = (await clips())[0];
  const song = path.join(scratch, `${name}.label`);
  const saved = await app.send({ type: "project.saveAs", path: song });
  const files = fs.existsSync(path.join(song, "audio")) ? fs.readdirSync(path.join(song, "audio")) : [];
  return { ok: reply.ok && saved.ok && !!clip && !clip.missing, start: clip?.start, files, said: `${reply.error ?? ""} missing: ${clip?.missing}, audio: ${files.join()}` };
};

// ---- From a song never saved ------------------------------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [guitar] });
await waitFor(async () => (await clips()).length === 1);
await app.send({ type: "clip.copy", ids: [(await clips())[0].id] });
await app.send({ type: "project.new", discardChanges: true });
const first = await pasteInto("From unsaved");
check("a clip from a song that was never saved plays in the next one", first.ok && first.files.join() === "Guitar.wav", first.said);

// The playhead is at the start in both songs: "after the copied clip" was a place in the song it came from.
check("...at the playhead, not after where it lay in the other song", first.start === 0, `start: ${first.start}`);

// ---- Cut at 2 s, pasted in another song --------------------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [guitar] });
await waitFor(async () => (await clips()).length === 1);
await app.send({ type: "clip.move", id: (await clips())[0].id, start: 2 });
await app.send({ type: "clip.cut", ids: [(await clips())[0].id] });
await app.send({ type: "project.new", discardChanges: true });
const cut = await pasteInto("From a cut");
check("a clip cut in one song goes to the playhead of the next", cut.ok && cut.start === 0, `start: ${cut.start}, ${cut.said}`);

// ---- From a saved song ------------------------------------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [bass] });
await waitFor(async () => (await clips()).length === 1);
await app.send({ type: "project.saveAs", path: path.join(scratch, "Source.label") });
await app.send({ type: "clip.copy", ids: [(await clips())[0].id] });
await app.send({ type: "project.new", discardChanges: true });
const second = await pasteInto("From saved");
check("a clip from a saved song plays in the next one, from a copy of its own", second.ok && second.files.join() === "Bass.wav", second.said);
check("the song it came from keeps its file", fs.existsSync(path.join(scratch, "Source.label", "audio", "Bass.wav")));

// ---- Saved under another name after copying: the old folder goes ------------------------------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [guitar] });
await waitFor(async () => (await clips()).length === 1);
await app.send({ type: "clip.copy", ids: [(await clips())[0].id] });
await app.send({ type: "project.saveAs", path: path.join(scratch, "Named.label") });
const here = await app.send({ type: "clip.paste" });
await sleep(300);
check("copied, then the song saved for the first time: the paste plays", here.ok && (await clips()).length === 2 && (await clips()).every((c) => !c.missing), JSON.stringify((await clips()).map((c) => c.missing)));
await app.send({ type: "project.new", discardChanges: true });
const third = await pasteInto("After naming");
check("...and in another song, too", third.ok && third.files.join() === "Guitar.wav", third.said);

// ---- Undo reaching back to before the first save -----------------------------------------------------
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "project.import", paths: [bass] });
await waitFor(async () => (await clips()).length === 1);
await app.send({ type: "clip.delete", ids: [(await clips())[0].id] });
await app.send({ type: "project.saveAs", path: path.join(scratch, "Undone.label") });
await app.send({ type: "edit.undo" });
await sleep(300);
check("a clip deleted before the first save comes back with its audio", (await clips()).length === 1 && !(await clips())[0].missing, JSON.stringify((await clips()).map((c) => c.missing)));

await app.send({ type: "project.new", discardChanges: true });
app.close();
