import { fileURLToPath } from "node:url";
// Engine round-trip test: import -> arrange -> save -> reopen -> compare -> play.
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { connect, shot, sleep } from "./cdp.mjs";

const scratch = path.join(path.dirname(fileURLToPath(import.meta.url)), ".work");
const media = path.join(scratch, "media");
const out = path.join(scratch, "test-out");
fs.rmSync(out, { recursive: true, force: true });
fs.mkdirSync(out, { recursive: true });

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const stateOf = async () => (await app.send({ type: "project.state" })).state;

// Collect ticks.
await app.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);

let s = await stateOf();
check("starts untitled and empty", s.untitled && s.tracks.length === 0, `name=${s.name}`);

const imp = await app.send({ type: "project.import", paths: [path.join(media, "Drums.wav"), path.join(media, "Chord.wav")], start: 0 });
check("import two WAVs", imp.ok && imp.clipIds.length === 2, JSON.stringify(imp.error ?? ""));

s = await stateOf();
check("two tracks named after files", s.tracks.map((t) => t.name).join(",") === "Drums,Chord", s.tracks.map((t) => t.name).join(","));
const [drums, chord] = s.tracks;
check("clip lengths match files", Math.abs(drums.clips[0].length - 4) < 0.001 && Math.abs(chord.clips[0].length - 6) < 0.001,
      `${drums.clips[0].length}, ${chord.clips[0].length}`);
check("dirty after import", s.dirty === true);

// Arrange: move the chord to 2 s, trim the drums to 3 s, set tempo.
check("move clip", (await app.send({ type: "clip.move", id: chord.clips[0].id, start: 2 })).ok);
check("trim clip", (await app.send({ type: "clip.trim", id: drums.clips[0].id, start: 0, length: 3, offset: 0 })).ok);
check("tempo 128", (await app.send({ type: "tempo.set", bpm: 128 })).ok);
check("undo tempo", (await app.send({ type: "edit.undo" })).ok && (await stateOf()).bpm === 120);
check("redo tempo", (await app.send({ type: "edit.redo" })).ok && (await stateOf()).bpm === 128);

// Peaks become available.
await sleep(800);
s = await stateOf();
check("peaks computed", s.tracks.every((t) => t.clips.every((c) => c.peaks.ready)));
const peakBytes = await app.evaluate(`fetch(new URL("/peaks/${s.tracks[0].clips[0].peaks.key}.bin", location.href)).then(r => r.arrayBuffer()).then(b => { const f = new Float32Array(b); return [b.byteLength, f[0], f[1], f[2], f[3]]; }).catch(e => String(e))`);
check("peaks served to the page", Array.isArray(peakBytes) && peakBytes[1] === 1 && peakBytes[2] === 48000, JSON.stringify(peakBytes));

// Save as, then reopen.
const bundle = path.join(out, "Round Trip.label");
const saved = await app.send({ type: "project.saveAs", path: bundle });
check("save as", saved.ok, saved.error ?? "");
const json = JSON.parse(fs.readFileSync(path.join(bundle, "project.json"), "utf8"));
// The version the engine writes (engine/daw/ProjectFormat.h), so a format bump doesn't need this edited.
const formatVersion = Number(fs.readFileSync(new URL("../../engine/daw/ProjectFormat.h", import.meta.url), "utf8").match(/currentVersion = (\d+)/)?.[1]);
check("project.json is versioned", json.format === "label-project" && json.version === formatVersion, `v${json.version}, engine ${formatVersion}`);
check("audio copied into bundle", fs.existsSync(path.join(bundle, "audio", "Drums.wav")) && json.tracks[0].clips[0].source === "audio/Drums.wav",
      json.tracks[0].clips[0].source);
const before = await stateOf();
check("clean after save", before.dirty === false && before.untitled === false && before.name === "Round Trip");

check("new song", (await app.send({ type: "project.new" })).ok && (await stateOf()).tracks.length === 0);
const opened = await app.send({ type: "project.open", path: bundle });
check("reopen", opened.ok, opened.error ?? "");
const after = await stateOf();
// Ids are per session and peak readiness is cache state; everything else must match.
const strip = (st) => JSON.stringify(st.tracks.map((t) => ({ ...t, id: 0, clips: t.clips.map((c) => ({ ...c, id: 0, peaks: 0 })) })).concat([st.bpm, st.timeSignature]));
check("reopened song is identical", strip(before) === strip(after));
check("clean after reopen", after.dirty === false);

// Play: the playhead moves and the master meter sees signal.
await app.send({ type: "transport.seek", time: 0 });
const reset = await app.send({ type: "audio.stats", reset: true });
await app.send({ type: "transport.play" });
await sleep(1500);
const stats = await app.send({ type: "audio.stats" });
await app.send({ type: "transport.stop" });
const ticks = await app.evaluate("window.__ticks");
const positions = ticks.filter((t) => t.playing).map((t) => t.position);
const loudest = Math.max(...ticks.map((t) => Math.max(...t.peakDb)));
check("playhead advanced", positions.length > 20 && positions.at(-1) > 1.2, `ticks=${positions.length} last=${positions.at(-1)?.toFixed(2)}`);
check("master meter saw audio", loudest > -20, `peak ${loudest.toFixed(1)} dBFS`);

// audio.stats (mixing step 9, tools/perf): what playing cost since the reset.
const blocksIn = (seconds) => (seconds * 1000) / stats.blockMs;
check("audio.stats counts the blocks played since its reset", reset.ok && stats.ok && stats.blockMs > 0
      && stats.blocks > blocksIn(1) && stats.blocks < blocksIn(stats.seconds + 1), JSON.stringify(stats).slice(0, 300));
check("…with how long they took, within what a block lasts", stats.meanMs > 0 && stats.maxMs >= stats.meanMs && stats.meanMs < stats.blockMs,
      `mean ${stats.meanMs?.toFixed(3)} ms, worst ${stats.maxMs?.toFixed(3)} ms of ${stats.blockMs?.toFixed(2)} ms`);
check("…and the song's tracks, no plugins in helpers", stats.tracks === 2 && stats.helpers === 0 && stats.helperLateBlocks === 0
      && Number.isInteger(stats.slowBlocks) && (stats.driverDropouts === null || Number.isInteger(stats.driverDropouts)));

// After an edit the UI gets it once (Tracktion's own note of the change doesn't send it again),
// as a patch with the one track that changed (Session::sendState).
await sleep(1500);
await app.evaluate(`window.__states = [];
  window.__JUCE__.backend.addEventListener("project.state", (s) => window.__states.push({ event: "state", names: s.tracks.map((t) => t.name), seq: s.seq }));
  window.__JUCE__.backend.addEventListener("project.patch", (p) => window.__states.push({ event: "patch", names: p.changed.map((t) => t.name), seq: p.seq, base: p.base }));
  true`);
const renamed = (await stateOf()).tracks[0];
await app.send({ type: "track.rename", id: renamed.id, name: "Renamed Once" });
await sleep(1500);
const states = await app.evaluate("window.__states");
check("an edit sends the UI the track it changed, once", states.length === 1 && states[0].event === "patch"
      && states[0].names.join() === "Renamed Once" && states[0].base === states[0].seq - 1, JSON.stringify(states));
const shown = await app.evaluate("[...document.querySelectorAll('.track-name')].map((e) => e.textContent).join('|')");
check("…and the window shows it", shown.includes("Renamed Once"), shown);

// A patch that doesn't follow what the window shows (one was missed): it asks for the whole song
// again (project.resend), which comes as a numbered project.state that the next patch follows.
await app.evaluate(`window.__states = [];
  window.__JUCE__.backend.emitByBackend("project.patch", JSON.stringify({ seq: 100001, base: 100000, changed: [] }));
  true`);
await sleep(1500);
// (The listener above also sees the planted patch itself.)
const resent = (await app.evaluate("window.__states")).filter((s) => s.event === "state");
check("a patch that doesn't follow brings the whole song again", resent.length === 1 && resent[0].seq > states[0].seq, JSON.stringify(resent));
await app.evaluate("window.__states = []; true");
await app.send({ type: "track.rename", id: renamed.id, name: "Renamed Twice" });
await sleep(1500);
const followed = await app.evaluate("window.__states");
check("…and the next edit's patch follows it", followed.length === 1 && followed[0].event === "patch" && followed[0].base === resent[0]?.seq, JSON.stringify(followed));
const shownAfter = await app.evaluate("[...document.querySelectorAll('.track-name')].map((e) => e.textContent).join('|')");
check("…and the window shows it", shownAfter.includes("Renamed Twice"), shownAfter);

// A clip's file going missing outside Label (and coming back) reaches the window by itself, with
// no edit: Label looks every 2 s (Session::noticeFilesComingAndGoing).
const drumsFile = path.join(bundle, "audio", "Drums.wav");
const aside = drumsFile + ".aside";
const missingShown = async (want) => {
  for (let i = 0; i < 20; i++) {
    const patches = await app.evaluate("window.__states");
    if (patches.some((p) => p.missing?.includes(want))) return true;
    await sleep(250);
  }
  return false;
};
await app.evaluate(`window.__states = [];
  window.__JUCE__.backend.addEventListener("project.patch", (p) => window.__states.push({ missing: p.changed.flatMap((t) => t.clips.map((c) => c.missing)) }));
  true`);
let moved = false;
try { fs.renameSync(drumsFile, aside); moved = true; } catch (e) { check("the drums file can be moved aside", false, String(e)); }
if (moved) {
  check("a file moved away outside Label shows as missing, with no edit", await missingShown(true));
  fs.renameSync(aside, drumsFile);
  await app.evaluate("window.__states = []; true");
  check("…and as there again once it's back", await missingShown(false));

  // Gone for good from the song's folder: the status bar offers to find it, and a folder that has
  // it (inside another one) brings it back (daw/MissingFiles).
  const elsewhere = fs.mkdtempSync(path.join(os.tmpdir(), "label-missing-"));
  fs.mkdirSync(path.join(elsewhere, "Old songs"));
  fs.renameSync(drumsFile, path.join(elsewhere, "Old songs", "Drums.wav"));
  const offered = async () => app.evaluate(`!!document.querySelector(".status-missing")`);
  for (let i = 0; i < 24 && !(await offered()); i++) await sleep(250);
  check("the status bar offers to find missing audio", await offered());
  await app.evaluate(`document.querySelector(".status-missing").click()`);
  for (let i = 0; i < 12 && !(await app.evaluate(`!!document.querySelector(".missing-files[open] li")`)); i++) await sleep(250);
  check("the window lists the file and what plays it", (await app.evaluate(`document.querySelector(".missing-files[open] .missing-name")?.textContent ?? ""`)) === "Drums.wav");
  await shot(app, "engine-missing-files");
  const nothing = await app.send({ type: "project.findMissingFiles", folder: fs.mkdtempSync(path.join(elsewhere, "empty-")) });
  check("a folder without it finds nothing", nothing.ok && nothing.found === 0 && nothing.files.length === 1, JSON.stringify(nothing));
  const back = await app.send({ type: "project.findMissingFiles", folder: elsewhere });
  check("a folder that has it brings it back into the song", back.ok && back.found === 1 && back.files.length === 0 && fs.existsSync(drumsFile), JSON.stringify(back));
  for (let i = 0; i < 12 && (await offered()); i++) await sleep(250);
  check("…and the offer goes away", !(await offered()));
  await app.evaluate(`[...document.querySelectorAll(".missing-files[open] button")].find((b) => b.textContent === "Close")?.click()`);
  fs.rmSync(elsewhere, { recursive: true, force: true });
}

console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
