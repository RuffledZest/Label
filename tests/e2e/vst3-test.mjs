import { fileURLToPath } from "node:url";
// VST3 hosting in the app with the test plugins from tests/fixtures: scan, add an effect from
// the mixer menu, open its own window, add a VST3 instrument track from + Track, export, and
// clean up (the test plugins are removed from the user's plugin list afterwards).
// Usage: node vst3-test.mjs   (app running with the DevTools port)
import { execSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { connect, sleep } from "./cdp.mjs";
import { countRunning, fixturesDir, hasWindow, helperName, kill } from "./platform.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const scratch = path.join(here, ".work");
const fixtures = fixturesDir;
const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);

if (!fs.existsSync(fixtures)) {
  console.log("FAIL  test plugins not built (cmake --build --preset windows-debug builds them)");
  process.exit(0);
}

await app.send({ type: "project.new", discardChanges: true });

// Scan the test-plugin folder (plus the system folders).
const scan = await app.send({ type: "plugins.scan", folders: [fixtures] });
const gain = scan.plugins?.find((p) => p.name === "Label Test Gain");
const synth = scan.plugins?.find((p) => p.name === "Label Test Synth");
const names = scan.plugins?.map((p) => p.name) ?? [];
check("the list is in order of name, whatever the scan found first", names.join() === [...names].sort((a, b) => a.localeCompare(b, "en", { sensitivity: "base" })).join(), names.join(", "));
check("scanning finds the test VST3s", scan.ok && gain && synth, scan.error ?? scan.plugins?.map((p) => p.name).join(", "));

// CLAP: the test .clap in the same folder holds three plugins.
const claps = scan.plugins?.filter((p) => p.format === "CLAP" && p.name.startsWith("Label Test CLAP")) ?? [];
check("scanning finds the test CLAP plugins too", claps.length === 3, claps.map((p) => p.name).join(", "));
const clapSynth = claps.find((p) => p.name === "Label Test CLAP Synth");
if (clapSynth) {
  const t = await app.send({ type: "track.add", kind: "instrument", plugin: clapSynth.id });
  const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 2 });
  await app.send({ type: "clip.setNotes", id: c.id, notes: [{ pitch: 69, start: 0, length: 3, velocity: 100 }] });
  const out = path.join(scratch, "clap.wav");
  fs.rmSync(out, { force: true });
  const exp = await app.send({ type: "project.export", format: "wav", bitDepth: 32, sampleRate: 48000, path: out });
  let peak = 0;
  if (exp.ok) {
    const buf = fs.readFileSync(out);
    for (let i = buf.indexOf("data") + 8; i + 4 <= buf.length; i += 4) peak = Math.max(peak, Math.abs(buf.readFloatLE(i)));
  }
  const st = (await app.send({ type: "project.state" })).state;
  const added = st.tracks.find((x) => x.id === t.id)?.plugins.find((p) => p.external);
  check("a CLAP instrument plays into an export, protected in a helper", exp.ok && peak > 0.2 && added?.isolated, `peak ${peak.toFixed(3)}`);
  await app.send({ type: "project.new", discardChanges: true });
}

// A plugin that crashes while being checked is skipped, and Label keeps running.
// Only one build's copy: MSVC puts each configuration in its own folder, and a Release build
// next to the Debug one would be found twice (as PluginHostTests does).
const crashingAll = path.resolve(fixtures, "..", "misbehaving-plugins", "LabelTestCrash_artefacts");
const crashing = ["Debug", "Release"].map((c) => path.join(crashingAll, c)).find((p) => fs.existsSync(p)) ?? crashingAll;
if (fs.existsSync(crashing)) {
  const bad = await app.send({ type: "plugins.scan", folders: [crashing] });
  check("a plugin that crashes while being scanned is skipped, with why",
    bad.ok && bad.newlySkipped.length === 1 && /crashed/.test(bad.newlySkipped[0].reason) && bad.skipped.some((p) => p.name === "Label Test Crash"),
    JSON.stringify(bad.newlySkipped ?? bad.error));
  check("Label is still running after it", (await app.send({ type: "project.state" })).ok);
  for (const p of bad.skipped ?? []) if (p.name.startsWith("Label Test")) await app.send({ type: "plugins.unskip", file: p.file });
  const left = await app.send({ type: "plugins.list" });
  check("the test plugin is off the skipped list again", !left.skipped.some((p) => p.name.startsWith("Label Test")));
}

// Reload so the menus know the new plugins (the UI fetches the list at start).
await app.evaluate("location.reload(), true");
await sleep(3000);
app.close();
const app2 = await connect();
const box2 = (js) => app2.evaluate(`JSON.stringify((${js})?.getBoundingClientRect() ?? null)`).then(JSON.parse);
const click2 = async (b) => {
  for (const type of ["mousePressed", "mouseReleased"])
    await app2.call("Input.dispatchMouseEvent", { type, x: b.left + b.width / 2, y: b.top + b.height / 2, button: "left", buttons: type === "mousePressed" ? 1 : 0, clickCount: 1 });
  await sleep(400);
};
// Waits up to 5 s for an element to exist (the reloaded page fetches the plugin list after start).
const waitBox = async (js) => {
  for (let i = 0; i < 50; i++) {
    await app2.evaluate(`(${js})?.scrollIntoView({ block: "nearest" })`); // a menu taller than its room scrolls
    const b = await box2(js);
    if (b) return b;
    await sleep(100);
  }
  return null;
};
const state2 = async () => (await app2.send({ type: "project.state" })).state;

// + Track: the VST3 instrument is in the menu.
await sleep(1000); // plugins.list reply
await click2(await waitBox(`document.querySelector(".add-track")`));
const synthItem = await waitBox(`[...document.querySelectorAll("[role=menuitem]")].find(e => e.textContent.startsWith("Label Test Synth"))`);
check("+ Track lists the VST3 instrument", synthItem !== null);
if (!synthItem) process.exit(0);
await click2(synthItem);
let s = await state2();
const track = s.tracks.find((t) => t.name === "Label Test Synth");
check("choosing it creates an instrument track with the plugin", track && track.kind === "instrument" && track.plugins[0]?.external, JSON.stringify(track?.plugins));

// Notes, then the VST3 effect from the mixer's + Effect menu.
const clip = await app2.send({ type: "clip.addMidi", trackId: track.id, start: 0, length: 2 });
await app2.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 69, start: 0, length: 3, velocity: 100 }] });
await app2.call("Input.dispatchKeyEvent", { type: "keyDown", key: "x", code: "KeyX", windowsVirtualKeyCode: 88 });
await app2.call("Input.dispatchKeyEvent", { type: "keyUp", key: "x", code: "KeyX", windowsVirtualKeyCode: 88 });
await sleep(500);
await click2(await box2(`document.querySelector(".strip:not(.strip-master) .insert-add")`));
await click2(await waitBox(`[...document.querySelectorAll("[role=menuitem]")].find(e => e.textContent === "Label Test Gain")`));
s = await state2();
const fx = s.tracks[0].plugins.find((p) => p.name === "Label Test Gain");
check("+ Effect lists and adds the VST3 effect", !!fx);

// Clicking it opens the plugin's own window.
await click2(await box2(`[...document.querySelectorAll(".insert-name")].find(e => e.textContent === "Label Test Gain")`));
await sleep(800);
check("clicking a VST3 effect opens its own window", hasWindow("Label Test Gain"));

// Crash protection: each third-party plugin runs in its own helper program. Killing the helpers
// is what a crashing plugin looks like to Label: it must carry on, say so, and reload them.
const helpers = () => countRunning(helperName);
s = await state2();
const plugins = () => s.tracks[0].plugins.filter((p) => p.external);
check("both plugins run in helper programs", plugins().length === 2 && plugins().every((p) => p.isolated) && helpers() >= 2,
  `${helpers()} helpers, ${JSON.stringify(plugins().map((p) => [p.name, p.isolated]))}`);
kill(helperName);
for (let i = 0; i < 40 && !plugins().every((p) => p.crashed); i++) {
  await sleep(250);
  s = await state2();
}
check("a crashed plugin is reported, and Label keeps running", plugins().every((p) => p.crashed) && (await app2.send({ type: "project.state" })).ok);
const crashNotice = await app2.evaluate(`document.querySelector(".notice")?.textContent ?? ""`);
check("…with a message saying so", /crashed/.test(crashNotice), crashNotice);
check("…and the slot says crashed", await app2.evaluate(`document.querySelectorAll(".insert[data-crashed=true]").length >= 1`));
await click2(await box2(`[...document.querySelectorAll(".insert-name")].find(e => e.textContent.startsWith("Label Test Gain"))`));
await sleep(1500);
for (const p of plugins().filter((p) => p.crashed && p.name !== "Label Test Gain")) await app2.send({ type: "plugin.reload", id: p.id });
s = await state2();
check("clicking a crashed plugin reloads it", plugins().every((p) => !p.crashed && p.isolated), JSON.stringify(plugins().map((p) => [p.name, p.crashed])));

// The "Run inside Label" switch, and back (it's the user's own setting).
const gainId = plugins().find((p) => p.name === "Label Test Gain").id;
await app2.send({ type: "plugin.setInside", id: gainId, inside: true });
s = await state2();
const inside = plugins().find((p) => p.name === "Label Test Gain");
await app2.send({ type: "plugin.setInside", id: gainId, inside: false });
s = await state2();
check("Run inside Label loads it into Label, and back into a helper", inside && !inside.isolated && plugins().find((p) => p.name === "Label Test Gain")?.isolated);
check("…inside Label it offers no automation lanes (yet); in a helper it does", inside && inside.laneParams === undefined
  && Array.isArray(plugins().find((p) => p.name === "Label Test Gain")?.laneParams));

// Plugin automation (mixing step 7): a VST3 parameter given a curve is offered as a lane.
let gainNow = plugins().find((p) => p.name === "Label Test Gain");
check("a VST3 in a helper offers no lanes before one of its controls is automated or moved", gainNow?.laneParams?.length === 0, JSON.stringify(gainNow?.laneParams));
const curve = await app2.send({ type: "automation.setPoints", key: `${gainNow.id}/0`, points: [0, 0.5, 0, 1, 0.2, 0] });
s = await state2();
gainNow = plugins().find((p) => p.name === "Label Test Gain");
check("…a parameter given a curve is offered as its lane", curve.ok && gainNow?.laneParams?.length === 1 && gainNow.laneParams[0].id === "0",
  JSON.stringify(curve.ok ? gainNow?.laneParams : curve));
check("…and the track's lanes include it", s.tracks[0].automation.lanes.some((l) => l.key === `${gainNow.id}/0` && l.points.length === 6),
  JSON.stringify(s.tracks[0].automation.lanes.map((l) => l.key)));
// Switched to run inside Label and back, the plugin keeps its curve.
for (const insideNow of [true, false]) {
  await app2.send({ type: "plugin.setInside", id: gainNow.id, inside: insideNow });
  s = await state2();
  const g = plugins().find((p) => p.name === "Label Test Gain");
  check(`…and keeps it ${insideNow ? "when run inside Label" : "back in a helper"}`,
    g?.laneParams?.some((p) => p.id === "0") && s.tracks[0].automation.lanes.some((l) => l.key === `${g.id}/0` && l.points.length === 6),
    JSON.stringify({ lanes: s.tracks[0].automation.lanes.map((l) => [l.key, l.points.length]), params: g?.laneParams }));
}

// Removing the plugin closes its window without crashing.
await app2.send({ type: "plugin.remove", id: fx.id });
await sleep(800);
check("removing the plugin closes its window", !hasWindow("Label Test Gain"));
check("the app is still running", (await app2.send({ type: "project.state" })).ok);

// Export: the VST3 synth is heard.
const out = path.join(scratch, "vst3.wav");
fs.rmSync(out, { force: true });
const exp = await app2.send({ type: "project.export", format: "wav", bitDepth: 32, sampleRate: 48000, path: out });
let peak = 0;
if (exp.ok) {
  const buf = fs.readFileSync(out);
  for (let i = buf.indexOf("data") + 8; i + 4 <= buf.length; i += 4) peak = Math.max(peak, Math.abs(buf.readFloatLE(i)));
}
check("an export plays the VST3 instrument", exp.ok && peak > 0.2, `peak ${peak.toFixed(3)}`);

// Clean up: take the test plugins off the user's plugin list.
await app2.send({ type: "project.new", discardChanges: true });
for (const p of (await app2.send({ type: "plugins.list" })).plugins.filter((p) => p.name.startsWith("Label Test")))
  await app2.send({ type: "plugins.forget", id: p.id });
// Settings are written 2 s after a change; the runner force-closes the app right after this test.
await sleep(3000);
const after = await app2.send({ type: "plugins.list" });
check("test plugins removed from the plugin list again", !after.plugins.some((p) => p.name.startsWith("Label Test")));

console.log(app2.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app2.close();
