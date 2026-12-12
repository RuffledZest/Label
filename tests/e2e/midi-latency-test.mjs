// Key-to-sound latency (daw/LatencyProbe, Audio Settings → MIDI → Key to sound): notes played on the
// MIDI input, timed to the master output, through a built-in instrument, the test VST3 synth
// protected in a helper, and the same synth inside Label. Prints the figures; checks they're
// plausible and that a protected plugin costs about one buffer more. The plugin's "inside" switch
// is put back as found.
// Usage: node midi-latency-test.mjs   (app running with the DevTools port; test plugins built)
import fs from "node:fs";
import { connect, sleep } from "./cdp.mjs";
import { fixturesDir } from "./platform.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const waitFor = async (fn, ms = 8000) => {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (await fn()) return true; await sleep(150); }
  return false;
};
const describe = (r) => r.ok ? `total ${r.totalMs.toFixed(1)} ms = Label ${r.engineMs.toFixed(1)} (worst ${r.worstMs.toFixed(1)}; ${r.notes.map((n) => n.toFixed(1)).join(", ")}) + device ${r.outputMs.toFixed(1)}` : r.error;

const user = await app.send({ type: "midi.settings" });
await app.send({ type: "midi.set", followSelection: true });
await app.send({ type: "project.new", discardChanges: true });
const audio = (await app.send({ type: "app.info" })).audio;
console.log(`      device: ${audio?.device} at ${audio?.sampleRate} Hz, ${audio?.bufferSize} samples (${audio ? (1000 * audio.bufferSize / audio.sampleRate).toFixed(1) : "?"} ms)`);
const bufferMs = audio ? 1000 * audio.bufferSize / audio.sampleRate : 10;

// ---- Nothing to measure through ----------------------------------------------------------------
const none = await app.send({ type: "midi.measureLatency" });
check("no track plays MIDI: it says so", !none.ok && none.code === "noTrack", JSON.stringify(none));

// ---- A built-in instrument ---------------------------------------------------------------------
await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
await waitFor(async () => (await state()).tracks[0]?.live === true);
await sleep(500);
const builtIn = await app.send({ type: "midi.measureLatency" });
console.log(`      built-in Keys: ${describe(builtIn)}`);
check("measures through a built-in instrument", builtIn.ok && builtIn.notes.length === 5, describe(builtIn));
check("in Label: within a few buffers (0-100 ms)", builtIn.ok && builtIn.engineMs >= 0 && builtIn.engineMs < 100, describe(builtIn));
check("the device's part is what it reports (more than 0)", builtIn.ok && builtIn.outputMs > 0, describe(builtIn));
const afterProbe = await app.send({ type: "midi.capture" });
check("its notes aren't left for Capture MIDI to pick up", !afterProbe.ok && afterProbe.code === "nothingPlayed", JSON.stringify(afterProbe));

await app.send({ type: "transport.play" });
await sleep(300);
const playing = await app.send({ type: "midi.measureLatency" });
await app.send({ type: "transport.stop" });
check("refused while the song plays", !playing.ok && /Stop the song/.test(playing.error ?? ""), JSON.stringify(playing));

// ---- The test synth, protected and inside ------------------------------------------------------
if (!fs.existsSync(fixturesDir)) {
  console.log("FAIL  test plugins not built (cmake --build --preset windows-debug builds them)");
} else {
  const scan = await app.send({ type: "plugins.scan", folders: [fixturesDir] });
  const synth = scan.plugins?.find((p) => p.name === "Label Test Synth");
  check("the test VST3 synth is found", !!synth, scan.error ?? "");
  if (synth) {
    const t = await app.send({ type: "track.add", kind: "instrument", plugin: synth.id });
    await waitFor(async () => (await state()).tracks.find((x) => x.id === t.id)?.live === true);
    await sleep(1500);   // the helper starts
    const pluginOf = async () => (await state()).tracks.find((x) => x.id === t.id)?.plugins.find((p) => p.external);
    const first = await pluginOf();
    const wasInside = first?.isolated === false;

    await app.send({ type: "plugin.setInside", id: first.id, inside: false });
    await sleep(1500);
    const protectedRun = await app.send({ type: "midi.measureLatency" });
    console.log(`      Label Test Synth, protected: ${describe(protectedRun)}`);
    check("measures through a protected plugin", protectedRun.ok && (await pluginOf())?.isolated === true, describe(protectedRun));

    await app.send({ type: "plugin.setInside", id: (await pluginOf()).id, inside: true });
    await sleep(1500);
    const insideRun = await app.send({ type: "midi.measureLatency" });
    console.log(`      Label Test Synth, inside Label: ${describe(insideRun)}`);
    check("measures through the same plugin inside Label", insideRun.ok && (await pluginOf())?.isolated === false, describe(insideRun));

    if (protectedRun.ok && insideRun.ok) {
      const extra = protectedRun.engineMs - insideRun.engineMs;
      console.log(`      protection adds ${extra.toFixed(1)} ms (a buffer is ${bufferMs.toFixed(1)} ms)`);
      check("protection costs about one buffer, not more than two", extra > -bufferMs && extra < 2.5 * bufferMs, `${extra.toFixed(1)} ms`);
    }

    await app.send({ type: "plugin.setInside", id: (await pluginOf()).id, inside: wasInside });
  }
}

await app.send({ type: "midi.set", followSelection: user.followSelection });
await app.send({ type: "project.new", discardChanges: true });
app.close();
