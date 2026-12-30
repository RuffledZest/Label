// The assistant and third-party plugins: it finds them, adds them, reads their controls and sets one by
// what it should read, on the test plugins from tests/fixtures (VST3 and CLAP, each in its helper).
// Usage: node ai-plugins-test.mjs   (app running with the DevTools port)
import fs from "node:fs";
import { connect, sleep } from "./cdp.mjs";
import { fixturesDir } from "./platform.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
if (!fs.existsSync(fixturesDir)) {
  console.log("FAIL  test plugins not built (cmake --build --preset windows-debug builds them)");
  process.exit(0);
}
const call = async (name, args = {}) => (await app.send({ type: "ai.call", name, args })).result;
const had = new Set((await app.send({ type: "plugins.list" })).plugins.map((p) => p.id));

try {
  await app.send({ type: "project.new", discardChanges: true });
  await app.send({ type: "plugins.scan", folders: [fixturesDir] });
  await app.send({ type: "ai.beginTurn" });

  const found = await call("list_plugins", { find: "Label Test" });
  const id = (name) => found.plugins.find((p) => p.name === name)?.plugin_id;
  check("the assistant finds the user's plugins, and which are instruments", id("Label Test Gain") && found.plugins.find((p) => p.name === "Label Test Synth")?.kind === "instrument", JSON.stringify(found));

  const track = await call("add_track", { kind: "instrument", preset: "koto" });
  const gain = await call("add_effect", { track_id: track.track_id, plugin_id: id("Label Test Gain") });
  check("it adds one to a track", gain.ok, JSON.stringify(gain));

  const read = await call("get_effect", { effect_id: gain.effect_id, find: "gain" });
  const param = read.params?.find((p) => p.name === "Gain");
  check("it reads a control as the plugin shows it", param && read.matching === 1 && parseFloat(param.shown) === 0 && param.shown !== "", JSON.stringify(read));

  const set = await call("set_effect_param", { effect_id: gain.effect_id, param: param.id, shown: "-12 dB" });
  const now = (await call("get_effect", { effect_id: gain.effect_id, find: "gain" })).params[0];
  // -24 to +12 dB, so -12 is a third of the way.
  check("set to what it should read, it reads that", set.ok && Math.abs(parseFloat(set.shown) + 12) < 0.11 && Math.abs(parseFloat(now.shown) + 12) < 0.11 && Math.abs(now.value - 1 / 3) < 0.005, JSON.stringify([set, now]));

  const far = await call("set_effect_param", { effect_id: gain.effect_id, param: param.id, shown: "-60 dB" });
  check("out of its reach, it says how far it goes and changes nothing", !far.ok && /-24/.test(far.error) && (await call("get_effect", { effect_id: gain.effect_id })).params.find((p) => p.name === "Gain").value === now.value, far.error);

  const clap = found.plugins.find((p) => p.name.startsWith("Label Test CLAP") && p.kind === "effect");
  if (clap) {
    const added = await call("add_effect", { track_id: track.track_id, plugin_id: clap.plugin_id });
    const params = await call("get_effect", { effect_id: added.effect_id });
    check("a CLAP plugin's controls read too", params.ok && params.params.length > 0 && params.params.every((p) => p.shown !== ""), JSON.stringify(params));
  }

  const swapped = await call("set_sound", { track_id: track.track_id, plugin_id: id("Label Test Synth") });
  const after = (await app.send({ type: "project.state" })).state.tracks.find((t) => t.id === track.track_id);
  check("it gives a track one of the user's instruments", swapped.ok && after.plugins.find((p) => p.instrument)?.name === "Label Test Synth", JSON.stringify(swapped));

  await app.send({ type: "ai.endTurn" });
  await sleep(200);
  await app.send({ type: "edit.undo" });
  check("all of it is one undo step", (await app.send({ type: "project.state" })).state.tracks.length === 0);
} finally {
  await app.send({ type: "project.new", discardChanges: true });
  // The list is the user's: only what this test found goes.
  for (const p of (await app.send({ type: "plugins.list" })).plugins ?? []) if (!had.has(p.id)) await app.send({ type: "plugins.forget", id: p.id });
  app.close();
}
