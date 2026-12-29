// What a big session costs: builds a song of many tracks in a running Label (default 200), plays it,
// and reports the audio's load and dropouts from audio.stats (mixing step 9, docs/plan-mix.md).
//
// Usage: node tools/perf/session-perf.mjs [path/to/Label.exe] [--tracks 200] [--seconds 30]
//                                         [--helpers 10] [--running] [--out file.json]
//                                         [--rate 48000] [--save song.label]
//
// It launches Label (the Release build if there is one, else Debug) with the test port open, and
// closes it at the end. Label must not be running already: the song it builds replaces whatever is
// open. --running uses a Label you started yourself with the test port (it's left open, on an empty
// song). The device and its buffer are whatever Label's audio settings say; nothing there changes.
//
// The song: 4 buses with Reverb; audio tracks (6 in 10) playing one long clip through EQ and
// Compressor, each sending to a bus; instrument tracks (Keys, a chord every beat) through EQ and
// Delay; and --helpers of the audio tracks also through the test VST3 gain, each in its own helper
// (needs the tests built: build/<preset>/tests/fixtures). Figures: while stopped, then while
// playing: time per block against how long a block lasts, the callback's CPU share, blocks slower
// than real time, the driver's dropouts (WASAPI doesn't count any) and helper blocks not ready.
// --rate is the sample rate of the audio file: one other than the device's shows what converting costs.
// --save keeps the song (Save As to that path), e.g. for tools/perf/edit-latency.mjs.
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { spawn } from "node:child_process";
import { connect, port, sleep, timingEnv } from "../../tests/e2e/cdp.mjs";
import { appName, buildDir, defaultApp, fixturesDir, isRunning, kill, recoveryFolder } from "../../tests/e2e/platform.mjs";

const args = process.argv.slice(2);
const option = (name, fallback) => {
  const i = args.indexOf(`--${name}`);
  return i >= 0 ? args[i + 1] : fallback;
};
const flagged = new Set(["--tracks", "--seconds", "--helpers", "--out", "--save", "--rate"]);
const positional = args.filter((a, i) => !a.startsWith("--") && !flagged.has(args[i - 1]));
const totalTracks = Number(option("tracks", 200));
const seconds = Number(option("seconds", 30));
const helperCount = Number(option("helpers", 10));
const fileRate = Number(option("rate", 48000));
const useRunning = args.includes("--running");
const releaseApp = path.join(buildDir, "engine", "LabelApp_artefacts", "Release", appName);
const exe = path.resolve(positional[0] ?? (fs.existsSync(releaseApp) ? releaseApp : defaultApp));
const buses = 4;

if (!(totalTracks > buses) || !(seconds > 0) || !(helperCount >= 0) || !(fileRate >= 8000)) {
  console.error("--tracks must be more than 4, --seconds more than 0, --helpers 0 or more, --rate 8000 or more.");
  process.exit(2);
}

// ---- Label --------------------------------------------------------------------------------------
if (useRunning) {
  if (!isRunning()) { console.error("--running: Label isn't running."); process.exit(2); }
} else {
  if (isRunning()) {
    console.error("Label is running. Close it first (this builds a new song in it), or pass --running to use it as it is.");
    process.exit(2);
  }
  if (!fs.existsSync(exe)) { console.error(`No Label at ${exe}. Build it first.`); process.exit(2); }
  // Closing Label at the end leaves a recovery file, which is cleared then: one there now is a
  // song of the user's that Label would offer back. Leave that alone.
  if (fs.existsSync(recoveryFolder) && fs.readdirSync(recoveryFolder).length > 0) {
    console.error(`Label has a song to recover (${recoveryFolder}): open Label and restore or discard it first.`);
    process.exit(2);
  }
  spawn(exe, [], { env: timingEnv, detached: true, stdio: "ignore" }).unref();
  // A Release build's page can take ~10 s to appear on a cold start, longer than connect waits.
  for (let t = 0; t < 60000; t += 500) {
    try {
      const pages = await (await fetch(`http://127.0.0.1:${port}/json`)).json();
      if (pages.some((p) => p.type === "page" && p.url !== "about:blank")) break;
    } catch {}
    await sleep(500);
  }
}
let app;
try {
  app = await connect();
} catch (e) {
  console.error(e?.message ?? String(e));
  if (!useRunning) kill(); // launched here: don't leave it open
  process.exit(1);
}
const send = async (command) => {
  const reply = await app.send(command);
  if (reply?.ok === false) throw new Error(`${command.type}: ${reply.error}`);
  return reply;
};
const info = await send({ type: "app.info" });

// ---- Material -----------------------------------------------------------------------------------
// One clip as long as the measurement (and a little more), shared by every audio track: a kick on
// each beat and a chord, at 48 kHz 16-bit stereo.
const work = fs.mkdtempSync(path.join(os.tmpdir(), "label-perf-"));
const clipSeconds = seconds + 10;
const wav = path.join(work, "Loop.wav");
{
  const rate = fileRate, n = Math.round(clipSeconds * rate), ch = 2;
  const buf = Buffer.alloc(44 + n * ch * 2);
  buf.write("RIFF", 0); buf.writeUInt32LE(36 + n * ch * 2, 4); buf.write("WAVE", 8);
  buf.write("fmt ", 12); buf.writeUInt32LE(16, 16); buf.writeUInt16LE(1, 20); buf.writeUInt16LE(ch, 22);
  buf.writeUInt32LE(rate, 24); buf.writeUInt32LE(rate * ch * 2, 28); buf.writeUInt16LE(ch * 2, 32); buf.writeUInt16LE(16, 34);
  buf.write("data", 36); buf.writeUInt32LE(n * ch * 2, 40);
  for (let i = 0; i < n; i++) {
    const t = i / rate, beat = t % 0.5;
    const kick = 0.5 * Math.exp(-beat * 18) * Math.sin(2 * Math.PI * 60 * beat);
    const chord = 0.1 * [220, 261.63, 329.63].reduce((s, f) => s + Math.sin(2 * Math.PI * f * t) / 3, 0);
    const v = Math.round(Math.max(-1, Math.min(1, kick + chord)) * 32767);
    buf.writeInt16LE(v, 44 + i * 4);
    buf.writeInt16LE(v, 46 + i * 4);
  }
  fs.writeFileSync(wav, buf);
}

// Whatever happens below, Label is left as it was found: an empty song, no test plugins in its
// list, and closed again if this launched it.
let scanned = [];
async function cleanUp() {
  try {
    await app.send({ type: "project.new", discardChanges: true });
    for (const p of scanned) if (p.name.startsWith("Label Test")) await app.send({ type: "plugins.forget", id: p.id });
    app.close();
  } finally {
    if (!useRunning) {
      kill();
      await sleep(1000);
      fs.rmSync(recoveryFolder, { recursive: true, force: true });
    }
    fs.rmSync(work, { recursive: true, force: true });
  }
}

let exitCode = 0;
try {
  await run();
} catch (e) {
  console.error(e?.stack ?? String(e));
  exitCode = 1;
} finally {
  await cleanUp();
}
process.exit(exitCode);

async function run() {
  let testGain = null;
  if (helperCount > 0) {
    const scan = await app.send({ type: "plugins.scan", folders: [fixturesDir] });
    scanned = scan.plugins ?? [];
    testGain = scanned.find((p) => p.name === "Label Test Gain");
    if (!testGain) throw new Error(`--helpers needs the test plugins (${fixturesDir}): build the tests, or pass --helpers 0.`);
  }

  // ---- The song -----------------------------------------------------------------------------------
  const began = Date.now();
  await send({ type: "project.new", discardChanges: true });
  const ids = (s) => s.tracks.map((t) => t.id);
  const state = async () => (await send({ type: "project.state" })).state;

  const first = await send({ type: "project.import", paths: [wav], start: 0 });
  await send({ type: "clip.copy", id: first.clipIds[0] });
  let audioTrack = (await state()).tracks[0].id;
  const playing = Math.round((totalTracks - buses) * 0.6);
  const instruments = totalTracks - buses - playing;

  const busIds = [];
  for (let b = 0; b < buses; b++) busIds.push((await send({ type: "track.add", kind: "bus", effect: "reverb" })).id);
  await send({ type: "send.add", trackId: audioTrack, busId: busIds[0] });

  let helpersAdded = 0;
  for (let i = 0; i < playing; i++) {
    if (i > 0) {
      audioTrack = (await send({ type: "track.add" })).id;
      // A paste at the copy's playhead goes after the last one pasted: put each back at 0.
      const pasted = await send({ type: "clip.paste", trackId: audioTrack, start: 0 });
      await send({ type: "clip.move", id: pasted.id, start: 0 });
      await send({ type: "send.add", trackId: audioTrack, busId: busIds[i % buses] });
    }
    await send({ type: "plugin.add", target: audioTrack, effect: "eq" });
    await send({ type: "plugin.add", target: audioTrack, effect: "compressor" });
    if (helpersAdded < helperCount) {
      await send({ type: "plugin.add", target: audioTrack, plugin: testGain.id });
      helpersAdded++;
    }
    if ((i + 1) % 20 === 0) console.log(`… ${i + 1} audio tracks`);
  }

  // A chord on every beat for the whole clip's length (clips in seconds, notes in beats; 120 bpm).
  const beats = clipSeconds * 2;
  for (let i = 0; i < instruments; i++) {
    const keys = await send({ type: "track.add", kind: "instrument", preset: "keys" });
    const clip = await send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: clipSeconds });
    const root = 48 + (i % 12);
    const notes = [];
    for (let b = 0; b < beats; b++)
      for (const step of [0, 4, 7]) notes.push({ pitch: root + step, start: b, length: 0.9, velocity: 90 });
    await send({ type: "clip.setNotes", id: clip.id, notes });
    await send({ type: "plugin.add", target: keys.id, effect: "eq" });
    await send({ type: "plugin.add", target: keys.id, effect: "delay" });
    if ((i + 1) % 20 === 0) console.log(`… ${i + 1} instrument tracks`);
  }
  const built = (Date.now() - began) / 1000;

  const t0 = Date.now();
  const final = await state();
  const stateMs = Date.now() - t0;
  console.log(`Built ${final.tracks.length} tracks in ${built.toFixed(0)} s (project.state takes ${stateMs} ms).`);
  if (option("save")) {
    const saveTo = path.resolve(option("save"));
    await send({ type: "project.saveAs", path: saveTo });
    console.log(`Saved as ${saveTo}`);
  }

  // ---- Measure ------------------------------------------------------------------------------------
  async function measure(label, ms) {
    await send({ type: "audio.stats", reset: true });
    await sleep(ms);
    return { label, ...(await send({ type: "audio.stats" })) };
  }

  await send({ type: "transport.stop" });
  await send({ type: "transport.seek", time: 0 });
  await sleep(3000); // let the helpers and caches settle
  const stopped = await measure("stopped", 5000);
  await send({ type: "transport.seek", time: 0 });
  await send({ type: "transport.play" });
  await sleep(500); // the first blocks after starting are taken out
  const played = await measure("playing", seconds * 1000);
  await send({ type: "transport.stop" });

  const device = played.device;
  const result = {
    date: new Date().toISOString(),
    label: { version: info.version, exe: path.basename(path.dirname(exe)) },
    machine: { cpu: os.cpus()[0]?.model.trim(), cores: os.cpus().length, memoryGB: Math.round(os.totalmem() / 2 ** 30), platform: `${os.platform()} ${os.release()}` },
    device: device && { driver: device.driver, name: device.device, sampleRate: device.sampleRate, bufferSize: device.bufferSize },
    song: { tracks: final.tracks.length, audio: playing, instruments, buses, helpers: played.helpers, buildSeconds: built, projectStateMs: stateMs },
    stopped, playing: played,
  };

  const row = (r) => {
    const load = r.blockMs > 0 ? `${((100 * r.meanMs) / r.blockMs).toFixed(0)}% mean, ${((100 * r.maxMs) / r.blockMs).toFixed(0)}% worst` : "no device";
    return `${r.label.padEnd(8)} ${String(r.blocks).padStart(6)} blocks  ${r.meanMs.toFixed(2)} ms mean, ${r.maxMs.toFixed(2)} ms worst of ${r.blockMs.toFixed(2)} ms (${load})  `
      + `CPU ${(100 * r.cpu).toFixed(0)}%  slow blocks ${r.slowBlocks}  driver dropouts ${r.driverDropouts ?? "not counted"}  helper blocks late ${r.helperLateBlocks}`;
  };
  console.log(`\n${result.machine.cpu}, ${result.machine.cores} threads, ${result.machine.memoryGB} GB`);
  console.log(device ? `${device.driver} / ${device.device}, ${device.sampleRate} Hz, buffer ${device.bufferSize}` : "no audio device open");
  console.log(`${result.song.tracks} tracks: ${playing} audio (EQ, Compressor, send), ${instruments} Keys (EQ, Delay), ${buses} buses (Reverb), ${played.helpers} plugins in helpers`);
  console.log(row(stopped));
  console.log(row(played));
  for (const h of played.lateHelpers) console.log(`  late: ${h.plugin} on ${h.track}: ${h.lateBlocks} blocks`);

  const out = path.resolve(option("out", path.join(buildDir, "perf", `session-${totalTracks}-${result.date.slice(0, 19).replace(/[:T]/g, "-")}.json`)));
  fs.mkdirSync(path.dirname(out), { recursive: true });
  fs.writeFileSync(out, JSON.stringify(result, null, 2));
  console.log(`\nWritten to ${out}`);
}
