// A Label of the pictures' own: started with the tests' settings (its songs and voices don't join the user's
// recent ones), driven through its page, and closed at the end with everything it wrote taken away.
import { spawn } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, sleep, timingEnv } from "../../tests/e2e/cdp.mjs";
import { appName, buildDir, defaultApp, isRunning, kill, recoveryFolder } from "../../tests/e2e/platform.mjs";

export const root = path.join(path.dirname(fileURLToPath(import.meta.url)), "..", "..");
const testVoice = path.join(root, "tests", "e2e", ".work", "voice", "Label Test Voice");

/** `app`: the Label to start (else the Release build: a Debug one shows gaps in the sound), `voice`: a
    voicebank to sing with (else the tests' made-up one). */
export async function startLabel({ app: exe, voice } = {}) {
  const release = path.join(buildDir, "engine", "LabelApp_artefacts", "Release", appName);
  const program = exe ?? (fs.existsSync(release) ? release : defaultApp);
  const voiceFolder = voice ?? testVoice;
  if (!fs.existsSync(program)) throw new Error(`No Label at ${program}: build it first.`);
  if (!fs.existsSync(voiceFolder)) throw new Error(`No voicebank at ${voiceFolder}: run tests/e2e/run-all.mjs --only vocal-test once, or name one.`);
  if (isRunning()) throw new Error("Label is running: close it first.");
  // Closing it leaves a recovery file, cleared then: one there now is a song of the user's.
  if (fs.existsSync(recoveryFolder) && fs.readdirSync(recoveryFolder).length > 0) throw new Error("Label has a song to recover: open it and restore or discard that first.");

  const work = fs.mkdtempSync(path.join(os.tmpdir(), "label-pictures-"));
  spawn(program, [], { env: timingEnv, detached: true, stdio: "ignore" }).unref();
  const app = await connect();

  const must = async (command) => {
    const reply = await app.send(command);
    if (!reply.ok) throw new Error(`${command.type}: ${reply.error}`);
    return reply;
  };
  const state = async () => (await must({ type: "project.state" })).state;
  const waitFor = async (test, ms = 20000) => {
    for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (await test()) return;
    throw new Error(`Waited too long for: ${test}`);
  };
  const key = async (k, code, windowsVirtualKeyCode, modifiers = 0) => {
    for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: k, code, windowsVirtualKeyCode, modifiers });
    await sleep(500);
  };
  /** Where something is: `js` gives an element. */
  const boxOf = async (js) => {
    const b = JSON.parse(await app.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`));
    if (!b || !b.width) throw new Error(`Not on screen: ${js}`);
    return b;
  };
  const press = async (js, times = 1) => {
    const b = await boxOf(js);
    const at = { x: b.x + Math.min(b.width / 2, 60), y: b.y + b.height / 2, button: "left" };
    for (let clickCount = 1; clickCount <= times; clickCount++)
      for (const type of ["mousePressed", "mouseReleased"]) await app.call("Input.dispatchMouseEvent", { ...at, type, clickCount, buttons: type === "mousePressed" ? 1 : 0 });
    await app.call("Input.dispatchMouseEvent", { type: "mouseMoved", x: 640, y: 4 });
    await sleep(500);
  };
  /** The window at a size of its own, whatever the screen's. */
  const size = (width, height, deviceScaleFactor = 1.25) => app.call("Emulation.setDeviceMetricsOverride", { width, height, deviceScaleFactor, mobile: false });
  const close = async () => {
    app.close();
    kill();
    await sleep(1000);
    fs.rmSync(recoveryFolder, { recursive: true, force: true });
    fs.rmSync(work, { recursive: true, force: true });
  };
  return { app, must, state, waitFor, key, boxOf, press, size, close, work, voiceFolder, plainVoice: path.basename(voiceFolder) === path.basename(testVoice) };
}
