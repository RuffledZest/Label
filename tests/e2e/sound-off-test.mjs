import { fileURLToPath } from "node:url";
// The ear protection (engine/dsp/OutputGuard): a dangerously loud sound is turned off, Label says so
// and names the track, and it comes back when asked. The loud sound is a 20 kHz tone, played through
// the real output for a few milliseconds. Leaves the setting as it found it.
import fs from "node:fs";
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";

const out = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work", "sound-off");
fs.mkdirSync(out, { recursive: true });
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);

/** A 48 kHz 32-bit float stereo WAV of a sine. */
function floatWav(file, seconds, hz, level) {
  const n = Math.round(seconds * 48000);
  const b = Buffer.alloc(44 + n * 8);
  b.write("RIFF", 0); b.writeUInt32LE(36 + n * 8, 4); b.write("WAVEfmt ", 8); b.writeUInt32LE(16, 16);
  b.writeUInt16LE(3, 20); b.writeUInt16LE(2, 22); b.writeUInt32LE(48000, 24); b.writeUInt32LE(48000 * 8, 28);
  b.writeUInt16LE(8, 32); b.writeUInt16LE(32, 34); b.write("data", 36); b.writeUInt32LE(n * 8, 40);
  for (let i = 0; i < n; i++) for (const c of [0, 4]) b.writeFloatLE(level * Math.sin((2 * Math.PI * hz * i) / 48000), 44 + i * 8 + c);
  fs.writeFileSync(file, b);
  return file;
}

const banner = () => app.evaluate(`document.querySelector(".sound-off")?.textContent ?? null`);
const until = async (want, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (want(await banner())) return true;
  return false;
};
const options = async () => (await app.send({ type: "audio.options" })).options;
const was = (await options()).outputGuard;
check("it's on unless someone switched it off", typeof was === "boolean", String(was));

try {
  await app.send({ type: "audio.set", outputGuard: true });
  await app.send({ type: "project.new", discardChanges: true });
  const paths = [floatWav(path.join(out, "Runaway.wav"), 20, 20000, 30), floatWav(path.join(out, "Fine.wav"), 20, 20000, 0.05)];
  const imported = await app.send({ type: "project.import", paths, start: 0 });
  check("import a runaway sound and a quiet one", imported.ok, imported.error ?? "");
  const tracks = (await app.send({ type: "project.state" })).state.tracks;
  const loud = tracks.find((t) => t.name === "Runaway");

  await app.send({ type: "track.setMute", id: loud.id, on: true });
  await app.send({ type: "transport.seek", time: 0 });
  await app.send({ type: "transport.play" });
  await sleep(1000);
  check("a quiet song plays on", (await banner()) === null);

  await app.send({ type: "track.setMute", id: loud.id, on: false });
  check("the runaway sound is turned off, and Label says so", await until((b) => b?.includes("dangerously loud")), String(await banner()));
  check("it names the loudest track", await until((b) => !!b?.includes("Runaway"), 1500), String(await banner()));
  await shot(app, "sound-off");

  await app.evaluate(`document.querySelector(".sound-off button").click(); true`);
  check("turned on while it's still that loud, it goes off again", (await until((b) => b === null, 1000), await sleep(400), await until((b) => !!b)));

  await app.send({ type: "track.setMute", id: loud.id, on: true });
  await sleep(300);
  await app.evaluate(`document.querySelector(".sound-off button").click(); true`);
  check("with the track muted, the sound comes back and stays", (await until((b) => b === null)) && (await sleep(700), (await banner()) === null));

  await app.send({ type: "track.setMute", id: loud.id, on: false });
  await until((b) => !!b);
  await app.send({ type: "transport.stop" });
  await app.send({ type: "track.setMute", id: loud.id, on: true });
  await sleep(300);
  check("stopping doesn't bring it back", !!(await banner()));
  await app.send({ type: "transport.play" });
  check("playing again does", await until((b) => b === null));
  await app.send({ type: "transport.stop" });

  check("it can be switched off", (await app.send({ type: "audio.set", outputGuard: false })).ok && (await options()).outputGuard === false);
} finally {
  await app.send({ type: "audio.set", outputGuard: was });
  await app.send({ type: "project.new", discardChanges: true });
}
check("the setting is as it was", (await options()).outputGuard === was);
process.exit(0);
