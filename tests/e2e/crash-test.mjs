import { fileURLToPath } from "node:url";
// Crash recovery: edit, wait for autosave, hard-kill, relaunch, recover.
// Usage: node crash-test.mjs <exe>
import { execSync, spawn } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { connect, sleep, debugEnv } from "./cdp.mjs";
import { closeMainWindow, isRunning, kill, recoveryFolder } from "./platform.mjs";

const exe = process.argv[2];
const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const recoveryFile = path.join(recoveryFolder, "recovery.json");
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const env = debugEnv;
const launch = () => spawn(exe, [], { env, detached: true, stdio: "ignore" });

kill();
await sleep(1000);
fs.rmSync(path.dirname(recoveryFile), { recursive: true, force: true });

let proc = launch();
await sleep(8000); // let the page finish loading before attaching
let app = await connect();
await sleep(1000);
await app.send({ type: "project.import", paths: [path.join(scratch, "media", "Drums.wav")], start: 1 });
await app.send({ type: "tempo.set", bpm: 97 });
await sleep(2500); // autosave fires ~1.5 s after the last edit
check("recovery file written after edits", fs.existsSync(recoveryFile));
app.close();

kill(); // simulate a crash: no chance to save or clean up
await sleep(1500);
check("recovery file survives the kill", fs.existsSync(recoveryFile));

proc = launch();
await sleep(8000);
app = await connect();
await sleep(1000);
let s = (await app.send({ type: "project.state" })).state;
check("relaunch offers recovery", s.recovery !== null && s.recovery !== undefined, JSON.stringify(s.recovery));

// Closed without an answer: the work is still there, and offered again.
app.close();
closeMainWindow();
for (let i = 0; i < 40 && isRunning(); i++) await sleep(250);
check("Label closes at the question", !isRunning());
check("the work isn't thrown away", fs.existsSync(recoveryFile));
kill();
await sleep(1000);
proc = launch();
await sleep(8000);
app = await connect();
await sleep(1000);
s = (await app.send({ type: "project.state" })).state;
check("the next start offers it again", !!s.recovery, JSON.stringify(s.recovery));

// Opening a song (as a double-click on one does) leaves it alone too.
const other = path.join(scratch, "recovery-other.label");
fs.rmSync(other, { recursive: true, force: true });
const saved = await app.send({ type: "project.saveAs", path: other });
await app.send({ type: "project.open", path: other });
check("...and keeps it when a song is saved or opened first", saved.ok && fs.existsSync(recoveryFile), saved.error ?? "");
const r = await app.send({ type: "project.recover", restore: true });
check("restore succeeds", r.ok, r.error ?? "");
s = (await app.send({ type: "project.state" })).state;
check("work is back", s.tracks.length === 1 && s.tracks[0].name === "Drums" && Math.abs(s.tracks[0].clips[0].start - 120 / 97) < 1e-6 && s.bpm === 97,
      `tracks=${s.tracks.map((t) => t.name)} bpm=${s.bpm} start=${s.tracks[0]?.clips[0]?.start}`);
check("recovered song is marked unsaved", s.dirty === true);
app.close();
kill();
