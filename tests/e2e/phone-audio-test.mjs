// A phone's recording (M4A) and a video's sound: listed and heard in the browser, imported as WAV,
// and put on a drum pad. Linux has no decoder for them: there Label says what to do.
// Usage: node phone-audio-test.mjs (app running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, shot, sleep } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work", "phone audio");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (test, ms = 8000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await test()) return true;
  return false;
};

fs.rmSync(scratch, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });
const phone = path.join(scratch, "New Recording 声.m4a"), video = path.join(scratch, "Clip.mp4");
fs.copyFileSync(path.join(here, "..", "fixtures", "audio", "phone.m4a"), phone);
fs.copyFileSync(path.join(here, "..", "fixtures", "audio", "video.mp4"), video);
await app.send({ type: "project.new", discardChanges: true });

if (process.platform === "linux") {
  const r = await app.send({ type: "project.import", paths: [phone] });
  check("the message says what to do", !r.ok && r.error.includes("Convert it to WAV or MP3"), r.error);
} else {
  const listed = await app.send({ type: "browser.list", path: scratch });
  check("the browser lists both", listed.ok && listed.files.map((f) => f.name).sort().join() === "Clip.mp4,New Recording 声.m4a", JSON.stringify(listed.files));
  const lengths = await app.send({ type: "browser.lengths", paths: [phone, video] });
  check("with how long they are", lengths.ok && lengths.seconds.every((s) => Math.abs(s - 3) < 0.1), JSON.stringify(lengths));
  const heard = await app.send({ type: "browser.preview", path: phone });
  check("one can be listened to", heard.ok, heard.error);
  await sleep(400);
  await app.send({ type: "browser.stopPreview" });

  const r = await app.send({ type: "project.import", paths: [phone, video] });
  check("both are imported", r.ok && r.clipIds?.length === 2 && !r.warnings?.length, JSON.stringify(r));
  const s = await state();
  const clips = s.tracks.map((t) => t.clips[0]);
  check("under their own names", s.tracks.map((t) => t.name).join() === "New Recording 声,Clip", s.tracks.map((t) => t.name).join());
  check("at their full length", clips.every((c) => Math.abs(c.length - 3) < 0.1), clips.map((c) => c.length).join());

  const song = path.join(scratch, "Song.label");
  await app.send({ type: "project.saveAs", path: song });
  check("the song keeps them as WAV", fs.readdirSync(path.join(song, "audio")).sort().join() === "Clip.wav,New Recording 声.wav", fs.readdirSync(path.join(song, "audio")).join());
  await waitFor(() => app.evaluate(`document.querySelectorAll(".clip canvas, .clip svg").length >= 2`));
  await sleep(500);
  await shot(app, "imported");

  const out = path.join(scratch, "Song.wav");
  await app.send({ type: "project.export", format: "wav", bitDepth: 16, sampleRate: 48000, path: out });
  const b = fs.readFileSync(out), data = b.indexOf("data") + 8;
  const peak = (from, to) => { let m = 0; for (let i = Math.floor(from * 48000) * 4; i < to * 48000 * 4; i += 2) m = Math.max(m, Math.abs(b.readInt16LE(data + i)) / 32768); return m; };
  check("they're heard where they should be", peak(0.1, 0.4) < 0.05 && peak(0.7, 1.4) > 0.3, `${peak(0.1, 0.4).toFixed(3)} ${peak(0.7, 1.4).toFixed(3)}`);

  const kit = await app.send({ type: "track.add", kind: "instrument", preset: "drums" });
  const drums = (await state()).tracks.find((t) => t.id === kit.id)?.plugins[0];
  const loaded = await app.send({ type: "plugin.loadPads", id: drums?.id, note: 36, paths: [video] });
  check("a video's sound goes on a drum pad", loaded.ok && !loaded.warnings?.length, JSON.stringify(loaded));
}

const broken = path.join(scratch, "Broken.m4a");
fs.writeFileSync(broken, "not audio");
const bad = await app.send({ type: "project.import", paths: [broken] });
check("a broken one says so", !bad.ok && bad.error === "Broken.m4a couldn't be opened. Convert it to WAV or MP3 and try again.", bad.error);
await app.send({ type: "project.new", discardChanges: true });
app.close();
