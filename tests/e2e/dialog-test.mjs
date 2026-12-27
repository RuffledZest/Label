import { fileURLToPath } from "node:url";
// Close with unsaved work -> "Save changes?" dialog -> Don't Save -> app exits cleanly.
// Then: crash with unsaved work -> relaunch -> "Restore unsaved work?" -> Restore.
// Usage: node dialog-test.mjs <exe>
import { execSync, spawn } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { connect, sleep, debugEnv } from "./cdp.mjs";
import { closeMainWindow as closeWindow, isRunning as running, kill, recoveryFolder, untitledFolder } from "./platform.mjs";

const exe = process.argv[2];
const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const env = debugEnv;
const recoveryFile = path.join(recoveryFolder, "recovery.json");
const untitledDir = untitledFolder;

kill(); await sleep(1000);
fs.rmSync(path.dirname(recoveryFile), { recursive: true, force: true });

// ---- Quit with unsaved changes ----
spawn(exe, [], { env, detached: true, stdio: "ignore" }); await sleep(8000);
let app = await connect();
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Chord.wav")], start: 0 });
await sleep(500);
closeWindow(); await sleep(800);
const title = await app.evaluate("document.querySelector('dialog[open] h2')?.textContent ?? null");
check("closing with unsaved work asks first", title === "Save changes to “Untitled”?", title !== null ? String(title) : await app.evaluate(`JSON.stringify({
  dialogs: [...document.querySelectorAll("dialog")].map((d) => (d.open ? "open: " : "") + (d.querySelector("h2")?.textContent ?? "?")),
  dirty: document.title })`));
check("app is still open while asking", running());
const body = () => app.evaluate("document.querySelector('dialog[open] p')?.textContent ?? ''");
check("with nothing recorded, it just asks", (await body()).startsWith("Your changes will be lost"), await body());
await app.evaluate("[...document.querySelectorAll('dialog[open] button')].find(b => b.textContent === 'Cancel').click(), true");
const take = path.join(scratch, "media", "Guitar Take 1.wav"); // named as a recording is
fs.copyFileSync(path.join(scratch, "media", "Chord.wav"), take);
await app.send({ type: "project.import", paths: [take], start: 0 });
await sleep(800);
closeWindow(); await sleep(1000);
check("with a recording in it, it says that goes too", (await body()).includes("with the recording in it"), await body());
await app.screenshot(path.join(scratch, "quit-dialog.png"));
await app.evaluate("[...document.querySelectorAll('dialog[open] button')].find(b => b.textContent === \"Don't Save\").click(), true");
await sleep(2500);
check("Don't Save quits", !running());
check("no recovery file after a deliberate quit", !fs.existsSync(recoveryFile));
check("discarded untitled song is cleaned up", !fs.existsSync(untitledDir) || fs.readdirSync(untitledDir).length === 0,
      fs.existsSync(untitledDir) ? fs.readdirSync(untitledDir).join(", ") : "");

// ---- Crash, then restore through the dialog ----
app.close();
spawn(exe, [], { env, detached: true, stdio: "ignore" }); await sleep(8000);
app = await connect();
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Drums.wav")], start: 0 });
await app.send({ type: "tempo.set", bpm: 140 });
await sleep(2500);
kill(); await sleep(1500);
check("recovery file present before relaunch", fs.existsSync(recoveryFile));

app.close();
spawn(exe, [], { env, detached: true, stdio: "ignore" }); await sleep(8000);
app = await connect();
await sleep(500);
const rTitle = await app.evaluate("document.querySelector('dialog[open] h2')?.textContent ?? null");
check("relaunch after a crash offers to restore", rTitle === "Restore unsaved work?", String(rTitle));
await app.screenshot(path.join(scratch, "recovery-dialog.png"));
await app.evaluate("[...document.querySelectorAll('dialog[open] button')].find(b => b.textContent === 'Restore').click(), true");
await sleep(800);
const s = (await app.send({ type: "project.state" })).state;
check("Restore brings the work back", s.tracks.length === 1 && s.bpm === 140 && s.dirty, `tracks=${s.tracks.length} bpm=${s.bpm}`);
check("dialog is gone", (await app.evaluate("document.querySelector('dialog[open]') === null")) === true);
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
kill();
fs.rmSync(path.dirname(recoveryFile), { recursive: true, force: true });
