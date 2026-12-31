// End-to-end tests: drive the real app through the WebView2 DevTools protocol.
//
//   node tests/e2e/run-all.mjs [path/to/the/app]   (Windows, or Linux with an X display: see platform.mjs)
//
// They close any running Label and clear its recovery file, so don't run them
// while you have unsaved work open. Your settings are put back afterwards (keepSettings.mjs). Generated audio and saved songs go in tests/e2e/.work.
//
// --state <folder>: a run that can stop and pick up again (tools/wsl/linux-e2e.ps1 uses it to
// pause when the PC runs low on memory). Each finished suite's output is kept in the folder; a
// file named "pause" there stops the run before the next suite (exit code 3); running again with
// the same folder skips the suites already done. A suite cut off part-way runs again from its start.
import { execSync, spawn, spawnSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, debugEnv, port, refreshCheckFile, useHook, hookPort } from "./cdp.mjs";
import { keepSettings } from "./keepSettings.mjs";
import { defaultApp, isRunning, kill as killApp, recoveryFolder, settingsFolder, unitTestsFor } from "./platform.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, "..", "..");
const args = process.argv.slice(2);
const stateAt = args.indexOf("--state");
const stateDir = stateAt >= 0 ? path.resolve(args[stateAt + 1] ?? "") : null;
// --only <suite,suite>: run just these (names with or without ".mjs"), e.g. while chasing one failure.
const onlyAt = args.indexOf("--only");
const only = onlyAt >= 0 ? new Set((args[onlyAt + 1] ?? "").split(",").map((n) => n.trim().replace(/(\.mjs)?$/, ".mjs")).filter((n) => n !== ".mjs")) : null;
const positional = args.filter((a, i) => !a.startsWith("--") && !(stateAt >= 0 && i === stateAt + 1) && !(onlyAt >= 0 && i === onlyAt + 1));
const exe = path.resolve(positional[0] ?? defaultApp);
if (stateAt >= 0 && !args[stateAt + 1]) {
  console.error("--state needs a folder.");
  process.exit(2);
}
const work = path.join(here, ".work");
const recovery = recoveryFolder;

const labelRunning = () => isRunning();
const kill = () => killApp();
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

if (!fs.existsSync(exe)) {
  console.error(`No app at ${exe}. Build it first (cmake --build --preset windows-debug).`);
  process.exit(2);
}
if (labelRunning() && !process.argv.includes("--force")) {
  console.error("Label is running. Close it first (the tests would discard its unsaved work), or pass --force.");
  process.exit(2);
}

// Something else already listening on the tests' port (a browser with remote debugging) would
// get every click meant for Label.
try {
  await fetch(`http://127.0.0.1:${port}/json`, { signal: AbortSignal.timeout(1000) });
  console.error(`Port ${port} is in use by another program. Close it or set LABEL_CDP_PORT to a free port.`);
  process.exit(2);
} catch {}

// The user's settings, put back when the run ends: finished, paused, failed or stopped with Ctrl+C.
// Label goes first, so it can't write its own over them.
const putSettingsBack = keepSettings(settingsFolder);
process.on("exit", () => {
  if (isRunning()) kill();
  putSettingsBack();
});
for (const signal of ["SIGINT", "SIGTERM", "SIGHUP"]) process.on(signal, () => process.exit(130));

// Suites that share one running app, then suites that launch and kill the app themselves.
// One to a line, so branches that each add a suite merge.
const shared = [
  "engine-test.mjs",
  "ui-test.mjs",
  ["edit-test.mjs", exe],
  "selection-test.mjs",
  "note-tools-test.mjs",
  "menus-test.mjs",
  "clip-join-test.mjs",
  "paste-songs-test.mjs",
  "repeat-test.mjs",
  "track-height-test.mjs",
  "vocal-test.mjs",
  "harmony-test.mjs",
  "keep-work-test.mjs",
  "pianoroll-test.mjs",
  "export-test.mjs",
  "export-vocals-test.mjs",
  "mixer-test.mjs",
  "sound-off-test.mjs",
  "effects-panel-test.mjs",
  "sends-test.mjs",
  "automation-test.mjs",
  "tap-recent-test.mjs",
  "song-zip-test.mjs",
  "unused-audio-test.mjs",
  "m2-beat-test.mjs",
  "drums-test.mjs",
  "pads-test.mjs",
  "slice-test.mjs",
  "melody-test.mjs",
  "steps-test.mjs",
  "sampler-test.mjs",
  "japanese-instruments-test.mjs",
  "phone-audio-test.mjs",
  "m3-song-test.mjs",
  "m4-editor-test.mjs",
  "sounds-test.mjs",
  "lyrics-sheet-test.mjs",
  "clip-voice-test.mjs",
  "voice-zip-test.mjs",
  "moved-voices-test.mjs",
  "voice-terms-test.mjs",
  "song-import-test.mjs",
  "vocal-pro-test.mjs",
  "midi-input-test.mjs",
  "midi-capture-test.mjs",
  "midi-record-modes-test.mjs",
  "midi-takes-test.mjs",
  "midi-devices-test.mjs",
  "vocal-live-test.mjs",
  "midi-quantise-test.mjs",
  "midi-latency-test.mjs",
  "midi-activity-test.mjs",
  "sound-delay-test.mjs",
  "midi-sustain-test.mjs",
  "midi-control-test.mjs",
  "english-test.mjs",
  "diffsinger-voice-test.mjs",
  "range-test.mjs",
  "browser-test.mjs",
  "fades-test.mjs",
  "follow-tempo-test.mjs",
  "stretch-test.mjs",
  "warp-test.mjs",
  "audio-quantize-test.mjs",
  "audio-pitch-test.mjs",
  "tempo-detect-test.mjs",
  "empty-track-test.mjs",
  "ux-test.mjs",
  "layout-test.mjs",
  "song-end-test.mjs",
  "follow-test.mjs",
  "panels-test.mjs",
  "tempo-test.mjs",
  "meters-test.mjs",
  "markers-test.mjs",
  "sections-test.mjs",
  "tracks-test.mjs",
  "folders-test.mjs",
  "take-copy-test.mjs",
  "history-test.mjs",
  "templates-test.mjs",
  "keys-test.mjs",
  "focus-test.mjs",
  "help-test.mjs",
  "ripple-test.mjs",
  "notes-test.mjs",
  "controllers-test.mjs",
  "arrange-done-test.mjs",
  "vst3-test.mjs",
  "plugin-editor-test.mjs",
  "ai-tools-test.mjs",
  "ai-plugins-test.mjs",
  "ai-assistant-test.mjs",
  "causes-test.mjs",
  "kept-sound-test.mjs",
  "resting-test.mjs",
  "ai-panel-test.mjs",
  "ai-chat-test.mjs",
  "mcp-test.mjs",
  "ai-evals-test.mjs",
  "asio-test.mjs",
];
const ownApp = ["close-flash-test.mjs", "crash-test.mjs", "dialog-test.mjs", "dirty-test.mjs", "settings-test.mjs", "ui-size-test.mjs", "i18n-test.mjs", "record-test.mjs", "takes-test.mjs"]
  .map((s) => [s, exe]);
if (only) {
  const all = [...shared, ...ownApp].map((s) => (Array.isArray(s) ? s[0] : s));
  const unknown = [...only].filter((n) => !all.includes(n));
  if (unknown.length) {
    console.error(`--only: no suite named ${unknown.join(", ")}.`);
    process.exit(2);
  }
  const keep = (s) => only.has(Array.isArray(s) ? s[0] : s);
  shared.splice(0, shared.length, ...shared.filter(keep));
  ownApp.splice(0, ownApp.length, ...ownApp.filter(keep));
}

// Finished suites' output, kept when the run has a state folder.
const doneDir = stateDir && path.join(stateDir, "suites");
const pauseFile = stateDir && path.join(stateDir, "pause");
const doneFile = (script) => doneDir && path.join(doneDir, script.replace(/\.mjs$/, ".txt"));
const isDone = (script) => !!doneDir && fs.existsSync(doneFile(script));
const resuming = !!doneDir && fs.existsSync(doneDir) && fs.readdirSync(doneDir).length > 0;
if (doneDir) fs.mkdirSync(doneDir, { recursive: true });
if (pauseFile) fs.rmSync(pauseFile, { force: true });

// The generated audio and test voice are shared; everything else in .work belongs to one suite, so
// a resumed run clears the rest and each suite starts as clean as in a full run.
const media = path.join(work, "media");
const voice = path.join(work, "voice", "Label Test Voice");
if (resuming) {
  for (const e of fs.existsSync(work) ? fs.readdirSync(work) : [])
    if (e !== "media" && e !== "voice") fs.rmSync(path.join(work, e), { recursive: true, force: true });
} else {
  fs.rmSync(work, { recursive: true, force: true });
}
if (!fs.existsSync(media))
  spawnSync(process.execPath, [path.join(here, "makewav.mjs"), media], { stdio: "ignore" });
// The synthetic test voicebank (Label never ships real voices), written by the unit-test app.
if (!fs.existsSync(voice)) spawnSync(unitTestsFor(exe), ["--make-test-voice", voice], { stdio: "ignore" });
// And the English (ARPAsing) one, beside it, for the suites that sing English.
const voiceEn = path.join(work, "voice", "Label Test Voice EN");
if (!fs.existsSync(voiceEn)) spawnSync(unitTestsFor(exe), ["--make-test-voice-en", voiceEn], { stdio: "ignore" });
if (!fs.existsSync(voice) || !fs.existsSync(voiceEn)) {
  console.error(`Couldn't write the test voicebank: no LabelTests at ${unitTestsFor(exe)}. Build the tests first.`);
  process.exit(2);
}
fs.rmSync(recovery, { recursive: true, force: true });
if (resuming) console.log(`Resuming: ${fs.readdirSync(doneDir).length} suites already done.`);

// Suites that crash a plugin on purpose leave crash notes where Report a Problem looks. The run's own go to
// .work/crash-notes at the end, so they aren't sent with a report of something else; one of Label itself is news.
const notesFolder = path.join(path.dirname(recovery), "Crashes");
const notesIn = () => (fs.existsSync(notesFolder) ? fs.readdirSync(notesFolder) : []);
const notesBefore = new Set(notesIn());
process.on("exit", () => {
  const left = notesIn().filter((n) => !notesBefore.has(n));
  if (left.length === 0) return;
  const kept = path.join(work, "crash-notes");
  fs.mkdirSync(kept, { recursive: true });
  for (const n of left) {
    fs.copyFileSync(path.join(notesFolder, n), path.join(kept, n));
    fs.rmSync(path.join(notesFolder, n));
  }
  const own = left.filter((n) => /^\d/.test(n));
  if (own.length > 0) console.log(`Label itself crashed during the run: ${own.map((n) => path.join(kept, n)).join(", ")}`);
});

const output = [];
// LABEL_TEST_NO_MIC=1 (or --no-mic): skip the suites that open a microphone (recording, takes,
// ASIO inputs), e.g. while the owner is using the mic in another app.
const noMic = process.argv.includes("--no-mic") || !!process.env.LABEL_TEST_NO_MIC;
const usesMic = new Set(["asio-test.mjs", "record-test.mjs", "takes-test.mjs"]);
const name = (suite) => (Array.isArray(suite) ? suite[0] : suite);

function pauseIfAsked() {
  if (!pauseFile || !fs.existsSync(pauseFile)) return;
  kill();
  fs.rmSync(recovery, { recursive: true, force: true });
  console.log(`\nPaused (asked to). ${fs.readdirSync(doneDir).length} suites done; run again with the same --state to go on.`);
  process.exit(3);
}

// A suite gets this long; one that runs over is ended and counted as a failure, so a single stuck
// suite (a reply that never came) can't hang the whole run with Label open and nothing happening.
const suiteMinutes = (script) => (script === "ai-evals-test.mjs" ? 20 : 10);

/** Runs a suite; true if it finished, false if it had to be ended (timed out). */
function run(suite) {
  const [script, ...extra] = Array.isArray(suite) ? suite : [suite];
  if (isDone(script)) {
    output.push(fs.readFileSync(doneFile(script), "utf8"));
    return true;
  }
  pauseIfAsked();
  if (noMic && usesMic.has(script)) {
    console.log(`\n── ${script}\nSKIP  uses the microphone (--no-mic)`);
    return true;
  }
  if (stateDir) fs.writeFileSync(path.join(stateDir, "current.txt"), script);
  fs.rmSync(refreshCheckFile, { force: true });
  const r = spawnSync(process.execPath, [path.join(here, script), ...extra],
                      { encoding: "utf8", timeout: suiteMinutes(script) * 60000, killSignal: "SIGKILL" });
  const timedOut = r.error?.code === "ETIMEDOUT" || r.signal === "SIGKILL";
  let text = (r.stdout ?? "") + (r.stderr ?? "");
  if (timedOut)
    text += `\nFAIL  ${script} timed out after ${suiteMinutes(script)} minutes (ended; the last line above is where it waited)`;
  // A suite that died (a SyntaxError, an exception nothing caught) may print no FAIL at all: it
  // counted as passed when the error's name wasn't one the summary looks for.
  else if (r.status !== 0 && !/^FAIL/m.test(text))
    text += `\nFAIL  ${script} ended with exit code ${r.status ?? r.signal} before reporting a failure (see above)`;
  // Label wrote a window refresh that differed from describing every track (Session::checkRefresh).
  if (fs.existsSync(refreshCheckFile)) {
    const report = fs.readFileSync(refreshCheckFile, "utf8").trim();
    if (report) text += `\nFAIL  a window refresh during ${script} left out a track's change:\n${report.slice(0, 4000)}`;
  }
  console.log(`\n── ${script}\n${text.trim()}`);
  output.push(text);
  if (doneDir) fs.writeFileSync(doneFile(script), text);
  return !timedOut;
}

/** Whether Label's page answers on the test port within `ms` (then a moment for it to settle). */
async function pageAnswers(ms) {
  if (useHook) { await sleep(8000); return true; } // the page connects out to the hook: nothing to ask
  for (const end = Date.now() + ms; Date.now() < end; await sleep(500)) {
    try {
      const pages = await (await fetch(`http://127.0.0.1:${port}/json`)).json();
      if (pages.some((p) => p.type === "page" && p.url !== "about:blank")) {
        await sleep(2000);
        return true;
      }
    } catch {}
  }
  return false;
}

/** Starts the shared Label and waits until its page answers. A fixed 8 s wasn't always enough: the
    first suite found no page on a busy PC, or when the new Label handed over to one still closing
    (Label is single-instance). Not up after a minute: it's ended and started once more. */
async function launch() {
  for (let attempt = 0; attempt < 2; attempt++) {
    spawn(exe, [], { env: debugEnv, detached: true, stdio: "ignore" }).unref();
    if (await pageAnswers(60000)) return;
    console.log(`(Label's page didn't answer on port ${port} within a minute: starting it again)`);
    kill();
    await sleep(2000);
  }
}

/** A fresh shared Label, after a suite that timed out left it in an unknown state. */
async function relaunch() {
  kill();
  await sleep(1000);
  fs.rmSync(recovery, { recursive: true, force: true });
  await launch();
}

/** Loads Label's page again, so a suite starts with a fresh window: the zoom, open panels and the
    selection live in the page, and one suite's zoom put the next one's buttons off the screen.
    The song and the settings are the engine's and stay. False if the page didn't come back. */
async function freshPage() {
  if (useHook) return true; // no DevTools to load it with
  const old = await connect();
  await old.evaluate("window.__beforeReload = true");
  await old.call("Page.reload");
  old.close();
  for (const end = Date.now() + 30000; Date.now() < end; await sleep(250)) {
    // A question asked while the page changes over fails: ask again.
    try {
      const app = await connect(); // waits until the page answers a command
      const loaded = await app.evaluate("!window.__beforeReload");
      app.close();
      if (loaded) return true;
    } catch {}
  }
  console.log("(Label's page didn't come back after a reload: starting Label again)");
  return false;
}

if (shared.some((s) => !isDone(name(s)))) {
  pauseIfAsked();
  kill();
  await sleep(1000);
  await launch();
}
let first = true;
for (const suite of shared) {
  const skipped = isDone(name(suite)) || (noMic && usesMic.has(name(suite)));
  if (!first && !skipped && !(await freshPage())) await relaunch();
  if (!skipped) first = false;
  if (!run(suite)) {
    await relaunch();
    first = true;
  }
}
kill();
await sleep(1000);
for (const suite of ownApp) {
  // A suite that died part-way leaves its Label running, and every later launch would hand over to
  // it (Label is single-instance) instead of starting: end it, and its recovery file, first.
  if (isRunning()) {
    kill();
    await sleep(1000);
    fs.rmSync(recovery, { recursive: true, force: true });
  }
  run(suite);
}
kill();
fs.rmSync(recovery, { recursive: true, force: true });
if (stateDir) fs.rmSync(path.join(stateDir, "current.txt"), { force: true });

const all = output.join("\n");
const passed = (all.match(/^PASS/gm) ?? []).length;
const failed = (all.match(/^FAIL/gm) ?? []).length;
const crashed = /^(\w*Error\b|.*Exception)/m.test(all);
const summary = `${passed} passed, ${failed} failed${crashed ? ", a suite crashed" : ""}`;
// A resumed run printed only its own suites: list every failure from the whole run.
if (resuming) console.log(`\nAll failures in this run:\n${(all.match(/^FAIL.*$/gm) ?? ["(none)"]).join("\n")}`);
console.log(`\n${summary}`);
if (stateDir) fs.writeFileSync(path.join(stateDir, "result.txt"), summary + "\n");
process.exit(failed || crashed ? 1 : 0);
