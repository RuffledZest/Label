// "Edited" in a big song: the refresh after an edit shows the edit at once, and whether the song
// differs from its saved copy is worked out just after it (Session::dirtyForRefresh). Label runs
// here with LABEL_DIRTY_CHECK_INLINE_MS=0, so this small song takes the big song's way.
// Usage: node dirty-test.mjs <exe>
import { spawn } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { connect, debugEnv, shot, sleep } from "./cdp.mjs";
import { kill, recoveryFolder } from "./platform.mjs";

const exe = process.argv[2];
const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);

kill(); await sleep(1000);
fs.rmSync(recoveryFolder, { recursive: true, force: true });
spawn(exe, [], { env: { ...debugEnv, LABEL_DIRTY_CHECK_INLINE_MS: "0" }, detached: true, stdio: "ignore" }).unref();
await sleep(8000);
const app = await connect();
const send = async (command) => {
  const reply = await app.send(command);
  if (reply?.ok === false) throw new Error(`${command.type}: ${reply.error}`);
  return reply;
};

// Every state the page is sent, in order.
// Each send is the whole song or a patch with the tracks that changed (Session::sendState); the
// song has one track, so its name is in either, or the patch left it as it was.
await app.evaluate(`(window.__states = [], window.__name = null,
  window.__JUCE__.backend.addEventListener("project.state", (s) => { window.__name = s.tracks[0]?.name ?? null; window.__states.push({ name: window.__name, dirty: s.dirty }); }),
  window.__JUCE__.backend.addEventListener("project.patch", (p) => { if (p.changed[0]) window.__name = p.changed[0].name; window.__states.push({ name: window.__name, dirty: p.dirty }); }),
  true)`);
const states = () => app.evaluate("window.__states");
const clear = () => app.evaluate("(window.__states = [], true)");
async function until(test, ms = 5000) {
  for (let t = 0; t < ms; t += 100) {
    const list = await states();
    if (list.some(test)) return list;
    await sleep(100);
  }
  return states();
}
const edited = () => app.evaluate("!!document.querySelector('.song-edited')");

const song = path.join(scratch, "dirty-test.label");
fs.rmSync(song, { recursive: true, force: true });
await send({ type: "project.new", discardChanges: true });
await send({ type: "project.import", paths: [path.join(scratch, "media", "Chord.wav")], start: 0 });
const id = (await send({ type: "project.state" })).state.tracks[0].id;

// Saving: clean in the very next state (the answer is worked out again for the new saved copy).
await clear();
await send({ type: "project.saveAs", path: song });
let list = await until((s) => s.dirty === false);
check("saving shows the song clean at once", list.length > 0 && list[0].dirty === false, JSON.stringify(list));

// An edit: shown in the first state after it, "Edited" just after.
await clear();
await send({ type: "track.rename", id, name: "Renamed" });
list = await until((s) => s.name === "Renamed" && s.dirty === true);
const first = list.find((s) => s.name === "Renamed");
check("the edit reaches the window before \"Edited\" is worked out", first?.dirty === false, JSON.stringify(list));
check("…and \"Edited\" follows", list.some((s) => s.name === "Renamed" && s.dirty === true), JSON.stringify(list));
await sleep(300);
check("the transport bar says Edited", await edited());
await shot(app, "dirty-edited");
check("project.state works it out itself", (await send({ type: "project.state" })).state.dirty === true);

// Undo back to the saved song: "Edited" goes again.
await clear();
await send({ type: "edit.undo" });
list = await until((s) => s.name !== "Renamed" && s.dirty === false);
check("undoing back to the saved song clears \"Edited\"", list.some((s) => s.name !== "Renamed" && s.dirty === false), JSON.stringify(list));
await sleep(300);
check("…in the transport bar too", !(await edited()));
check("…and project.state agrees", (await send({ type: "project.state" })).state.dirty === false);

// A burst of edits: each shows, and "Edited" is right once they stop.
await clear();
for (let i = 1; i <= 5; i++) await send({ type: "track.rename", id, name: `Burst ${i}` });
list = await until((s) => s.name === "Burst 5" && s.dirty === true);
check("after a burst of edits the last one shows, Edited", list.some((s) => s.name === "Burst 5" && s.dirty === true), JSON.stringify(list));

// Saving after the burst: clean straight away.
await clear();
await send({ type: "project.save" });
list = await until((s) => s.dirty === false);
check("saving after edits shows the song clean at once", list.length > 0 && list[0].dirty === false, JSON.stringify(list));

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
await send({ type: "project.new", discardChanges: true });
app.close();
kill();
await sleep(1000);
fs.rmSync(recoveryFolder, { recursive: true, force: true });
fs.rmSync(song, { recursive: true, force: true });
