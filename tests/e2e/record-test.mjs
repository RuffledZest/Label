import { fileURLToPath } from "node:url";
// Recording (M5 step 1): arm a track (opens the default microphone), record with R, see the take
// grow on its lane, stop; then record again, hard-kill Label mid-take, relaunch, recover, and the
// cut-off take is back on its track.
// Needs a microphone (any input device Windows has). Usage: node record-test.mjs <exe>
import { execSync, spawn } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const exe = process.argv[2];
const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const recovery = path.join(process.env.LOCALAPPDATA, "Label", "Recovery");
const journal = path.join(recovery, "Recording.json");
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const env = { ...process.env, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: "--remote-debugging-port=9222" };
const launch = () => spawn(exe, [], { env, detached: true, stdio: "ignore" });
const kill = () => { try { execSync("taskkill /F /IM Label.exe", { stdio: "ignore" }); } catch {} };
const state = async (app) => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await fn()) return true;
  return false;
};
const pressR = async (app) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "r", code: "KeyR", windowsVirtualKeyCode: 82, text: "r" });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "r", code: "KeyR", windowsVirtualKeyCode: 82 });
};

kill();
await sleep(1000);
fs.rmSync(recovery, { recursive: true, force: true });
fs.mkdirSync(scratch, { recursive: true });

launch();
await sleep(8000);
let app = await connect();
await sleep(1000);

// Pressing record with nothing armed explains what to do.
let r = await app.send({ type: "transport.record" });
check("record with nothing armed says to arm a track", !r.ok && r.code === "nothingArmed", r.error ?? "");

const added = await app.send({ type: "track.add", kind: "audio" });
const trackId = added.id;
await waitFor(async () => app.evaluate(`!!document.querySelector(".toggle-arm")`));

// Arm by clicking the track header's round button: the first time opens the default microphone.
await app.evaluate(`document.querySelector(".toggle-arm").click()`);
const armed = await waitFor(async () => (await state(app)).tracks[0]?.armed === true, 8000);
let s = await state(app);
check("arming opens an input and arms the track", armed && !!s.tracks[0].input, `input=${s.tracks[0].input} inputs=${s.inputs.length}`);
if (!armed) {
  const notice = await app.evaluate(`document.querySelector("[role=alert], .notice")?.textContent ?? ""`);
  console.log("FAIL  no microphone to record from: " + notice);
  process.exit(0);
}
check("the header shows the input and monitor switch",
      await app.evaluate(`!!document.querySelector(".track-input select") && !!document.querySelector(".toggle-monitor")`));

// R records; the take grows on the lane while it does.
await app.send({ type: "transport.seek", time: 1 });
await pressR(app);
check("R starts recording", await waitFor(async () => (await state(app)).recording === true));
await sleep(1200);
const width1 = await app.evaluate(`document.querySelector(".live-take")?.getBoundingClientRect().width ?? 0`);
await sleep(1200);
const width2 = await app.evaluate(`document.querySelector(".live-take")?.getBoundingClientRect().width ?? 0`);
check("the take grows on its lane while recording", width1 > 10 && width2 > width1 + 20, `${width1.toFixed(0)} -> ${width2.toFixed(0)} px`);
check("a journal of the take is written while recording", fs.existsSync(journal));
await app.screenshot(path.join(scratch, "recording.png"));

await pressR(app);
check("R again stops recording", await waitFor(async () => (await state(app)).recording === false));
await waitFor(async () => (await state(app)).tracks[0].clips.length === 1);
s = await state(app);
const take = s.tracks[0].clips[0];
check("the take is a clip where recording started", !!take && Math.abs(take.start - 1) < 0.3 && take.length > 1.5 && take.length < 5,
      take ? `start=${take.start.toFixed(2)} length=${take.length.toFixed(2)}` : "no clip");
check("its audio isn't missing", take && !take.missing);
check("it is named like its take file", take?.name === "Audio 1 Take 1", take?.name);
check("the journal is gone once the take is safe", !fs.existsSync(journal));
check("the song is past its end marker? no: the end follows the take", s.end >= take.start + take.length);

// Record again, then crash mid-take.
await app.send({ type: "transport.seek", time: take.start + take.length + 1 });
await pressR(app);
await waitFor(async () => (await state(app)).recording === true);
await sleep(2500);
check("journal written before the crash", fs.existsSync(journal));
app.close();
kill();
await sleep(1500);

launch();
await sleep(8000);
app = await connect();
await sleep(1000);
s = await state(app);
check("relaunch offers recovery", !!s.recovery);
r = await app.send({ type: "project.recover", restore: true });
check("restore succeeds", r.ok, r.error ?? JSON.stringify(r.warnings ?? []));
s = await state(app);
const clips = s.tracks[0]?.clips ?? [];
const cut = clips.find((c) => c.start > take.start + take.length);
check("the take cut off by the crash is back on its track", clips.length === 2 && !!cut && cut.length > 1 && !cut.missing,
      clips.map((c) => `${c.start.toFixed(2)}+${c.length.toFixed(2)}${c.missing ? " missing" : ""}`).join(", "));
check("the journal is cleared after recovery", !fs.existsSync(journal));

// The takes hold real sound from the microphone, not silence.
const level = (file) => {
  const b = fs.readFileSync(file);
  let at = 12, peak = 0;
  while (at + 8 <= b.length) {
    const id = b.toString("ascii", at, at + 4), size = b.readUInt32LE(at + 4);
    if (id === "data") {
      for (let i = at + 8; i + 3 <= Math.min(b.length, at + 8 + size); i += 3) peak = Math.max(peak, Math.abs(b.readIntLE(i, 3)) / 8388608);
      return peak;
    }
    at += 8 + size + (size & 1);
  }
  return 0;
};
const audioFolder = path.join(s.path ?? "", "audio");
const takeFiles = s.untitled
  ? fs.readdirSync(path.join(process.env.LOCALAPPDATA, "Label", "Untitled"))
      .map((d) => path.join(process.env.LOCALAPPDATA, "Label", "Untitled", d, "audio"))
      .filter((d) => fs.existsSync(d))
      .flatMap((d) => fs.readdirSync(d).filter((f) => f.includes("Take")).map((f) => path.join(d, f)))
  : fs.readdirSync(audioFolder).map((f) => path.join(audioFolder, f));
const peaks = takeFiles.map(level);
check("the takes hold sound from the microphone (not digital silence)", peaks.length >= 2 && peaks.every((p) => p > 0),
      peaks.map((p) => (20 * Math.log10(Math.max(p, 1e-9))).toFixed(1) + " dBFS").join(", "));

// Disarming closes the microphone Label opened for it.
await app.send({ type: "track.setArm", id: s.tracks[0].id, on: true });
await app.send({ type: "track.setArm", id: s.tracks[0].id, on: false });
const opts = (await app.send({ type: "audio.options" })).options;
check("disarming the last track closes the microphone again", opts.current?.input === null, `input=${opts.current?.input}`);

// Monitoring: the headphone switch on the header turns hearing the input on and off.
const tid = s.tracks[0].id;
await app.send({ type: "track.setArm", id: tid, on: true });
await waitFor(async () => app.evaluate(`!!document.querySelector(".toggle-monitor")`));
const monitoring = !!(await state(app)).tracks[0].monitor;
await app.evaluate(`document.querySelector(".toggle-monitor").click()`);
const flipped = await waitFor(async () => !!(await state(app)).tracks[0].monitor === !monitoring);
await app.evaluate(`document.querySelector(".toggle-monitor").click()`);
const back = await waitFor(async () => !!(await state(app)).tracks[0].monitor === monitoring);
check("the monitor switch turns hearing the input on and off", flipped && back,
  `${monitoring} -> ${await app.evaluate(`document.querySelector(".toggle-monitor").getAttribute("aria-pressed")`)}`);

// Count-in: a bar of clicks first, then the take starts at the playhead.
await app.evaluate(`document.querySelector(".count-in").click()`);
check("the count-in button turns it on", await waitFor(async () => (await state(app)).countIn === true));
s = await state(app);
const bar = (60 / s.bpm) * s.timeSignature[0];
const from = Math.ceil(Math.max(...s.tracks[0].clips.map((c) => c.start + c.length))) + 2;
await app.send({ type: "transport.seek", time: from });
await pressR(app);
await waitFor(async () => (await state(app)).recording === true);
await sleep((bar + 1.5) * 1000);
await pressR(app);
await waitFor(async () => (await state(app)).recording === false);
await waitFor(async () => (await state(app)).tracks[0].clips.length === 3);
s = await state(app);
const counted = s.tracks[0].clips.find((c) => c.start > from - 1);
check("with count-in, the take starts at the playhead after a bar of clicks", !!counted && Math.abs(counted.start - from) < 0.3 && counted.length < bar + 1.2,
  counted ? `bar ${bar.toFixed(2)} s; take ${counted.start.toFixed(2)}+${counted.length.toFixed(2)}` : "no take");
await app.evaluate(`document.querySelector(".count-in").click()`);
await waitFor(async () => (await state(app)).countIn === false);
await app.send({ type: "track.setArm", id: tid, on: false });

app.close();
kill();
