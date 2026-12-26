// Works in one song for a long time, and reports whether Label gets heavier: memory, handles, sound
// gaps, how long an edit takes. What a short test can't see: a little lost on every edit, every
// minute of playing, every panel opened.
//
// Usage: node tools/perf/long-session.mjs [path/to/Label.exe] [--minutes 120] [--idle] [--out file.json]
//
// It opens the demo song, adds a vocal track with the tests' voice (written by any e2e run), loops the
// song with the master turned all the way down, and keeps editing: notes, lyrics, clips, faders,
// tracks, undo, panels, a save every five minutes. Every edit is taken back or replaced, so the song
// stays the same size: what grows is Label. --idle only plays. At the end it opens an empty song, to
// tell what belonged to the song from what is lost.
//
// Label must not be running; its settings (recent songs, panels) are put back afterwards.
import { execFileSync, spawn } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { connect, port, sleep, timingEnv } from "../../tests/e2e/cdp.mjs";
import { appName, buildDir, defaultApp, isRunning, product, recoveryFolder, windows } from "../../tests/e2e/platform.mjs";

const args = process.argv.slice(2);
const option = (name, fallback) => (args.includes(`--${name}`) ? args[args.indexOf(`--${name}`) + 1] : fallback);
const minutes = Number(option("minutes", 120));
const idle = args.includes("--idle");
const releaseApp = path.join(buildDir, "engine", "LabelApp_artefacts", "Release", appName);
const given = args.find((a, i) => !a.startsWith("--") && !["--minutes", "--out"].includes(args[i - 1]));
const exe = path.resolve(given ?? (fs.existsSync(releaseApp) ? releaseApp : defaultApp));
const voice = path.resolve("tests/e2e/.work/voice/Label Test Voice");
const stop = (why) => { console.error(why); process.exit(2); };

if (!windows) stop("Windows only for now: it reads memory and handles through PowerShell.");
if (!(minutes > 0)) stop("--minutes must be more than 0.");
if (isRunning()) stop("Label is running: close it first.");
if (!fs.existsSync(exe)) stop(`No Label at ${exe}. Build it first.`);
if (!fs.existsSync(voice)) stop(`No test voice at ${voice}: run any e2e suite once (tests/e2e/run-all.mjs).`);
if (fs.existsSync(recoveryFolder) && fs.readdirSync(recoveryFolder).length > 0)
  stop(`Label has a song to recover (${recoveryFolder}): open Label and restore or discard it first.`);

const work = fs.mkdtempSync(path.join(os.tmpdir(), "label-long-"));
// Engine settings live beside JUCE's other applications' (engine/daw/DawEngine.cpp, openSettings).
const settingsFolder = path.join(process.env.APPDATA, product);
const settings = fs.readdirSync(settingsFolder, { withFileTypes: true }).filter((f) => f.isFile()).map((f) => path.join(settingsFolder, f.name)).map((f) => [f, fs.readFileSync(f)]);
const label = spawn(exe, [], { env: timingEnv, stdio: "ignore" });

/** Label's own process, and its window's (WebView2) with all it started, in MB. */
function memory() {
  const script = `$all = Get-CimInstance Win32_Process -Property ProcessId,ParentProcessId; $ids = @(${label.pid}); do { $n = $ids.Count; $ids += $all | Where-Object { $ids -contains $_.ParentProcessId -and $ids -notcontains $_.ProcessId } | ForEach-Object ProcessId } while ($ids.Count -gt $n)
$own = Get-Process -Id ${label.pid}; $rest = Get-Process -Id ($ids | Select-Object -Skip 1) -ErrorAction SilentlyContinue
@{ engine = $own.PrivateMemorySize64/1MB; window = ($rest | Measure-Object PrivateMemorySize64 -Sum).Sum/1MB; handles = $own.HandleCount; threads = $own.Threads.Count } | ConvertTo-Json -Compress`;
  return JSON.parse(execFileSync("pwsh", ["-NoProfile", "-Command", script], { encoding: "utf8" }));
}

let app, exitCode = 0;
try {
  for (let t = 0; t < 60; t++) {
    try { if ((await (await fetch(`http://127.0.0.1:${port}/json`)).json()).some((p) => p.type === "page" && p.url !== "about:blank")) break; } catch {}
    await sleep(1000);
  }
  app = await connect();
  await run();
} catch (e) {
  console.error(e?.stack ?? String(e));
  exitCode = 1;
} finally {
  app?.close();
  label.kill();
  await sleep(2000);
  for (const [file, was] of settings) fs.writeFileSync(file, was);
  fs.rmSync(recoveryFolder, { recursive: true, force: true });
  fs.rmSync(work, { recursive: true, force: true });
}
process.exit(exitCode);

async function run() {
  let slowest = 0, commands = 0;
  const send = async (command) => {
    const t = performance.now();
    const reply = await app.send(command);
    slowest = Math.max(slowest, performance.now() - t);
    commands++;
    if (reply?.ok === false) throw new Error(`${command.type}: ${reply.error}`);
    return reply;
  };
  const press = (key, code, modifiers = 0) => ["rawKeyDown", "keyUp"].reduce((p, type) =>
    p.then(() => app.call("Input.dispatchKeyEvent", { type, key, code, windowsVirtualKeyCode: key.toUpperCase().charCodeAt(0), modifiers })), Promise.resolve());

  await send({ type: "project.new", template: "demo", discardChanges: true });
  await send({ type: "master.setVolume", db: -100 });
  const vocal = (await send({ type: "track.add", kind: "vocal" })).id;
  await send({ type: "vocal.setVoice", trackId: vocal, path: voice });
  const clip = (await send({ type: "clip.addMidi", trackId: vocal, start: 0, length: 16 })).id;
  await send({ type: "project.saveAs", path: path.join(work, "Long.label") });
  const start = (await send({ type: "project.state" })).state;
  const other = start.tracks.find((t) => t.id !== vocal && t.clips?.length);
  await send({ type: "transport.setRange", start: 0, end: 30 });
  await send({ type: "transport.setLoop", on: true });
  await send({ type: "transport.play" });

  /** One round of ordinary work; the song ends as it began. */
  const round = async (n) => {
    const notes = Array.from({ length: 16 }, (_, i) => ({ pitch: 55 + ((n * 7 + i * 5) % 17), start: i * 2, length: 1.5 + ((n * 13 + i) % 40) / 100, velocity: 100, lyric: "らりるれろ"[(n + i) % 5] }));
    await send({ type: "clip.setNotes", id: clip, notes });
    const moving = other.clips[0];
    await send({ type: "clip.move", id: moving.id, start: moving.start + 1 });
    await send({ type: "edit.undo" });
    for (let i = 0; i <= 20; i++)
      await send({ type: "track.setVolume", id: other.id, db: -((i * 3) % 20), gesture: i === 0 ? "start" : i === 20 ? "end" : "move" });
    await send({ type: "edit.undo" });
    if (n % 5 === 0) {
      const extra = (await send({ type: "track.add", kind: "instrument", preset: "keys" })).id;
      await send({ type: "plugin.add", target: extra, effect: "reverb" });
      await send({ type: "track.delete", id: extra });
    }
    if (n % 3 === 0) await press("xdb"[(n / 3) % 3], `Key${"XDB"[(n / 3) % 3]}`);
  };

  const rows = [];
  const measure = async (label) => {
    await app.call("HeapProfiler.collectGarbage"); // what is still held, not what waits to be swept
    const heap = await app.call("Runtime.getHeapUsage");
    const t = performance.now();
    await send({ type: "project.state" });
    const stateMs = performance.now() - t;
    const stats = await send({ type: "audio.stats", reset: true });
    const m = memory();
    const row = { label, minute: (Date.now() - began) / 60000, ...m, js: heap.result.usedSize / 2 ** 20, slowBlocks: stats.slowBlocks, blocks: stats.blocks, meanMs: stats.meanMs, blockMs: stats.blockMs, stateMs, slowestMs: slowest, commands };
    slowest = 0;
    rows.push(row);
    const f = (v, w, d = 0) => v.toFixed(d).padStart(w);
    console.log(`${label.padEnd(9)} engine ${f(m.engine, 5)} MB  window ${f(m.window, 5)} MB  script ${f(row.js, 4)} MB  handles ${f(m.handles, 5)}  threads ${f(m.threads, 3)}  slow blocks ${row.slowBlocks}/${row.blocks}  block ${f(row.meanMs, 5, 2)}/${f(row.blockMs, 5, 2)} ms  state ${f(stateMs, 4)} ms  slowest ${f(row.slowestMs, 5)} ms  ${commands} commands`);
  };

  const began = Date.now();
  await sleep(10000);
  await measure("start");
  let next = 1, saved = 0, n = 0;
  while (Date.now() - began < minutes * 60000) {
    if (idle) await sleep(1000);
    else { await round(n++); await sleep(500); }
    const minute = (Date.now() - began) / 60000;
    if (!idle && minute >= saved + 5) { saved += 5; await send({ type: "project.save" }); }
    if (minute >= next) { await measure(`${next} min`); next += minutes >= 60 ? 5 : 1; }
  }
  await send({ type: "transport.stop" });
  await send({ type: "project.new", discardChanges: true });
  await sleep(20000);
  await measure("new song");

  // Growth once the undo history and caches had time to fill: from a third of the way to the end.
  const working = rows.slice(1, -1), from = working[Math.floor(working.length / 3)], to = working.at(-1);
  if (to && to !== from) {
    const hours = (to.minute - from.minute) / 60;
    const per = (k) => ((to[k] - from[k]) / hours).toFixed(0);
    console.log(`\nPer hour, from ${from.label} on: engine ${per("engine")} MB, window ${per("window")} MB, script ${per("js")} MB, handles ${per("handles")}, threads ${per("threads")}`);
  }
  const out = path.resolve(option("out", path.join(buildDir, "perf", `long-session-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, "-")}.json`)));
  fs.mkdirSync(path.dirname(out), { recursive: true });
  fs.writeFileSync(out, JSON.stringify(rows, null, 2));
  console.log(`Written to ${out}`);
}
