// End-to-end tests: drive the real app through the WebView2 DevTools protocol.
//
//   node tests/e2e/run-all.mjs [path/to/Label.exe]
//
// They close any running Label and clear its recovery file, so don't run them
// while you have unsaved work open. Generated audio and saved songs go in tests/e2e/.work.
import { execSync, spawn, spawnSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { debugEnv, port } from "./cdp.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, "..", "..");
const exe = path.resolve(process.argv.slice(2).find((a) => !a.startsWith("--")) ?? path.join(repo, "build", "windows", "engine", "LabelApp_artefacts", "Debug", "Label.exe"));
const work = path.join(here, ".work");
const recovery = path.join(process.env.LOCALAPPDATA, "Label", "Recovery");

const labelRunning = () => execSync('tasklist /FI "IMAGENAME eq Label.exe"').toString().includes("Label.exe");
const kill = () => spawnSync("taskkill", ["/F", "/IM", "Label.exe"], { stdio: "ignore" });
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

fs.rmSync(work, { recursive: true, force: true });
spawnSync(process.execPath, [path.join(here, "makewav.mjs"), path.join(work, "media")], { stdio: "ignore" });
// The synthetic test voicebank (Label never ships real voices), written by the unit-test app.
const unitTests = path.join(path.dirname(exe), "..", "..", "..", "tests", "LabelTests_artefacts", path.basename(path.dirname(exe)), "LabelTests.exe");
spawnSync(unitTests, ["--make-test-voice", path.join(work, "voice", "Label Test Voice")], { stdio: "ignore" });
fs.rmSync(recovery, { recursive: true, force: true });

const output = [];
// LABEL_TEST_NO_MIC=1 (or --no-mic): skip the suites that open a microphone (recording, takes,
// ASIO inputs), e.g. while the owner is using the mic in another app.
const noMic = process.argv.includes("--no-mic") || !!process.env.LABEL_TEST_NO_MIC;
const usesMic = new Set(["asio-test.mjs", "record-test.mjs", "takes-test.mjs"]);
const run = (script, ...args) => {
  if (noMic && usesMic.has(script)) {
    console.log(`\n── ${script}\nSKIP  uses the microphone (--no-mic)`);
    return;
  }
  const r = spawnSync(process.execPath, [path.join(here, script), ...args], { encoding: "utf8" });
  const text = (r.stdout ?? "") + (r.stderr ?? "");
  console.log(`\n── ${script}\n${text.trim()}`);
  output.push(text);
};

// Suites that share one running app.
const env = debugEnv;
kill();
await sleep(1000);
spawn(exe, [], { env, detached: true, stdio: "ignore" }).unref();
await sleep(8000);
run("engine-test.mjs");
run("ui-test.mjs");
run("edit-test.mjs", exe);
run("selection-test.mjs");
run("vocal-test.mjs");
run("pianoroll-test.mjs");
run("export-test.mjs");
run("mixer-test.mjs");
run("sends-test.mjs");
run("automation-test.mjs");
run("m2-beat-test.mjs");
run("m3-song-test.mjs");
run("m4-editor-test.mjs");
run("english-test.mjs");
run("song-end-test.mjs");
run("vst3-test.mjs");
run("asio-test.mjs");
kill();
await sleep(1000);

// Suites that launch and kill the app themselves.
run("crash-test.mjs", exe);
run("dialog-test.mjs", exe);
run("settings-test.mjs", exe);
run("record-test.mjs", exe);
run("takes-test.mjs", exe);
kill();
fs.rmSync(recovery, { recursive: true, force: true });

const all = output.join("\n");
const passed = (all.match(/^PASS/gm) ?? []).length;
const failed = (all.match(/^FAIL/gm) ?? []).length;
const crashed = /^(Error|TypeError|.*Exception)/m.test(all);
console.log(`\n${passed} passed, ${failed} failed${crashed ? ", a suite crashed" : ""}`);
process.exit(failed || crashed ? 1 : 0);
