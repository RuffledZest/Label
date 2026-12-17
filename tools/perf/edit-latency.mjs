// How long an edit takes to reach the window in a big song: opens a copy of a saved song in a
// running Label, renames a track a few times, and times each one inside the page, from sending
// the command until the state it sets off has arrived (the whole song or a patch; what the UI
// waits for).
//
// Usage: node tools/perf/edit-latency.mjs <song.label> [path/to/Label.exe] [--edits 8]
//
// Make a big song with `node tools/perf/session-perf.mjs --save <song.label>`. The song itself is
// never changed: a copy is opened and thrown away. Like session-perf it launches Label (the
// Release build if there is one) with the test port open, and closes it at the end; Label must not
// be running already.
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { spawn } from "node:child_process";
import { connect, port, sleep, timingEnv } from "../../tests/e2e/cdp.mjs";
import { appName, buildDir, defaultApp, isRunning, kill, recoveryFolder } from "../../tests/e2e/platform.mjs";

const args = process.argv.slice(2);
const option = (name, fallback) => {
  const i = args.indexOf(`--${name}`);
  return i >= 0 ? args[i + 1] : fallback;
};
const positional = args.filter((a, i) => !a.startsWith("--") && args[i - 1] !== "--edits");
const edits = Number(option("edits", 8));
const song = positional[0] && path.resolve(positional[0]);
const releaseApp = path.join(buildDir, "engine", "LabelApp_artefacts", "Release", appName);
const exe = path.resolve(positional[1] ?? (fs.existsSync(releaseApp) ? releaseApp : defaultApp));

if (!song || !fs.existsSync(path.join(song, "project.json")) || !(edits > 0)) {
  console.error("Usage: node tools/perf/edit-latency.mjs <song.label> [Label.exe] [--edits 8]");
  process.exit(2);
}
if (isRunning()) { console.error("Label is running. Close it first."); process.exit(2); }
if (!fs.existsSync(exe)) { console.error(`No Label at ${exe}. Build it first.`); process.exit(2); }
if (fs.existsSync(recoveryFolder) && fs.readdirSync(recoveryFolder).length > 0) {
  console.error(`Label has a song to recover (${recoveryFolder}): open Label and restore or discard it first.`);
  process.exit(2);
}

const work = fs.mkdtempSync(path.join(os.tmpdir(), "label-edit-latency-"));
const copy = path.join(work, path.basename(song));
fs.cpSync(song, copy, { recursive: true });

spawn(exe, [], { env: timingEnv, detached: true, stdio: "ignore" }).unref();
// A Release build's page can take ~10 s to appear on a cold start, longer than connect waits.
for (let t = 0; t < 60000; t += 500) {
  try {
    const pages = await (await fetch(`http://127.0.0.1:${port}/json`)).json();
    if (pages.some((p) => p.type === "page" && p.url !== "about:blank")) break;
  } catch {}
  await sleep(500);
}

let app;
let exitCode = 0;
try {
  app = await connect();
  const send = async (command) => {
    const reply = await app.send(command);
    if (reply?.ok === false) throw new Error(`${command.type}: ${reply.error}`);
    return reply;
  };
  const opened = Date.now();
  await send({ type: "project.open", path: copy, discardChanges: true });
  const state = (await send({ type: "project.state" })).state;
  console.log(`${exe}\n${path.basename(song)}: ${state.tracks.length} tracks, opened in ${((Date.now() - opened) / 1000).toFixed(1)} s`);
  await sleep(3000); // let plugins and helpers settle

  // Timed in the page: send the rename, wait for the state that carries it.
  const timeOne = (id, name) => app.evaluate(`new Promise((resolve) => {
    const b = window.__JUCE__.backend;
    const t0 = performance.now();
    let replied = 0;
    // The whole song or a patch with the tracks that changed (Session::sendState).
    const arrived = (tracks) => {
      if (!tracks.some((t) => t.id === ${JSON.stringify(id)} && t.name === ${JSON.stringify(name)})) return;
      b.removeEventListener(whole);
      b.removeEventListener(patch);
      resolve({ reply: replied - t0, state: performance.now() - t0 });
    };
    const whole = b.addEventListener("project.state", (s) => arrived(s.tracks));
    const patch = b.addEventListener("project.patch", (p) => arrived(p.changed));
    const rid = 800000 + Math.floor(Math.random() * 99999);
    const done = b.addEventListener("__juce__complete", ({ promiseId }) => {
      if (promiseId === rid) { b.removeEventListener(done); replied = performance.now(); }
    });
    b.emitEvent("__juce__invoke", { name: "label_invoke", params: [{ type: "track.rename", id: ${JSON.stringify(id)}, name: ${JSON.stringify(name)} }], resultId: rid });
  })`);

  const track = state.tracks[Math.floor(state.tracks.length / 2)];
  const times = [];
  for (let i = 0; i < edits; i++) {
    const t = await timeOne(track.id, `${track.name} ${i + 1}`);
    times.push(t.state);
    console.log(`edit ${i + 1}: reply ${t.reply.toFixed(0)} ms, state in the page ${t.state.toFixed(0)} ms`);
    await sleep(500);
  }
  const sorted = [...times].sort((a, b) => a - b);
  console.log(`median ${sorted[Math.floor(sorted.length / 2)].toFixed(0)} ms, fastest ${sorted[0].toFixed(0)} ms, slowest ${sorted.at(-1).toFixed(0)} ms`);
} catch (e) {
  console.error(e?.stack ?? String(e));
  exitCode = 1;
} finally {
  try { await app?.send({ type: "project.new", discardChanges: true }); app?.close(); } catch {}
  kill();
  await sleep(1000);
  fs.rmSync(recoveryFolder, { recursive: true, force: true });
  fs.rmSync(work, { recursive: true, force: true });
}
process.exit(exitCode);
