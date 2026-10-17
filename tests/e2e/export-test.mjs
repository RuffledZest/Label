import { fileURLToPath } from "node:url";
// Export: the dialog opens with Ctrl+E; a song exports to WAV in the background with progress.
// Usage: node export-test.mjs   (expects the app already running with the DevTools port)
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);

await app.send({ type: "project.new", discardChanges: true });
const t = await app.send({ type: "track.add", kind: "instrument", preset: "pad" });
const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 4 });
await app.send({ type: "clip.setNotes", id: c.id, notes: [57, 60, 64].map((pitch) => ({ pitch, start: 0, length: 6, velocity: 100 })) });

// Ctrl+E opens the dialog.
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "e", code: "KeyE", windowsVirtualKeyCode: 69, modifiers: 2 });
await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: "e", code: "KeyE", windowsVirtualKeyCode: 69, modifiers: 2 });
await sleep(500);
check("Ctrl+E opens Export Song", (await app.evaluate("document.querySelector('dialog[open] h2')?.textContent")) === "Export Song");
await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
await sleep(300);

// Export with a path (the native save dialog is the one part a script can't drive).
await app.evaluate(`window.__progress = []; window.__JUCE__.backend.addEventListener("export.progress", (p) => window.__progress.push(p.progress)); true`);
const out = path.join(scratch, "Pad export.wav");
fs.rmSync(out, { force: true });
const reply = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: out });
check("export finishes", reply.ok && reply.path === out, reply.error ?? "");
check("the WAV file is written", fs.existsSync(out) && fs.statSync(out).size > 48000 * 6 * 4, `${fs.existsSync(out) ? fs.statSync(out).size : 0} bytes`);
const progress = await app.evaluate("window.__progress");
check("progress events arrive", progress.length >= 1, `${progress.length} events`);

// Playback still works after exporting (the render frees the live graph).
await app.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
await app.send({ type: "transport.seek", time: 0 });
await app.send({ type: "transport.play" });
await sleep(1200);
await app.send({ type: "transport.stop" });
const ticks = await app.evaluate("window.__ticks");
const loud = Math.max(-100, ...ticks.map((t) => Math.max(...t.peakDb)));
check("playback and meters still work after an export", ticks.filter((t) => t.playing).length > 10 && loud > -40, `ticks=${ticks.length} peak=${loud.toFixed(1)}`);

// Nothing to export in an empty song.
await app.send({ type: "project.new", discardChanges: true });
const empty = await app.send({ type: "project.export", format: "wav", bitDepth: 24, sampleRate: 48000, path: path.join(scratch, "empty.wav") });
check("an empty song explains there's nothing to export", !empty.ok && /nothing to export/i.test(empty.error), empty.error);

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
