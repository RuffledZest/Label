// ASIO (needs an ASIO driver; skipped without one): Audio Settings offers ASIO; switching to it
// opens the interface (no "Windows default" to follow), playback runs and the meters move, arming
// a track opens the interface's inputs and recording through it makes a take; the driver's own
// settings window is offered when it has one. A driver that opens but sends no audio is refused
// (Label stays on the previous output). The audio settings the machine had are put back.
// Usage: node asio-test.mjs (app running with the DevTools port)
import { connect, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const options = async () => (await app.send({ type: "audio.options" })).options;
const state = async () => (await app.send({ type: "project.state" })).state;

const before = await options();

if (!before.drivers.includes("ASIO")) {
  console.log("SKIP  no ASIO driver on this machine");
  app.close();
  process.exit(0);
}

try {
  await app.send({ type: "project.new", discardChanges: true });
  const set = await app.send({ type: "audio.set", driver: "ASIO" });

  // A driver that opens but never plays (Realtek ASIO gets into this state) must not leave the
  // user in silence: Label says so and stays on the previous output, which still plays.
  if (!set.ok && /isn't playing any sound/.test(set.error ?? "")) {
    const kept = (await options()).current;
    check("a stuck ASIO driver is refused with a reason, keeping the previous output",
      kept.driver === before.current.driver && kept.device === before.current.device, set.error);
    await app.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
    await app.send({ type: "transport.seek", time: 0 });
    await app.send({ type: "transport.play" });
    await sleep(1000);
    await app.send({ type: "transport.stop" });
    const moved = (await app.evaluate("window.__ticks")).some((x) => x.position > 0.3);
    check("…and playback still runs on it", moved);
    console.log("SKIP  ASIO playback and recording: the driver on this machine isn't sending audio right now (restart it to test)");
    throw "skip";
  }

  const asio = await options();
  check("Audio Settings switches to ASIO", set.ok && asio.current?.driver === "ASIO", set.error ?? JSON.stringify(asio.current));
  check("…the interface is input and output, with no Windows default to follow",
    asio.outputs.length > 0 && asio.current.followsSystem === false && asio.current.outputPairs.length >= 1, JSON.stringify(asio.current));
  check("…its buffer sizes and rates come from the driver", asio.bufferSizes.length > 0 && asio.sampleRates.length > 0);

  // The settings dialog shows it (no "Windows default" entry for ASIO).
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: ",", code: "Comma", windowsVirtualKeyCode: 188, modifiers: 2 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: ",", code: "Comma", windowsVirtualKeyCode: 188, modifiers: 2 });
  await sleep(800);
  const dialog = await app.evaluate(`JSON.stringify({ driver: document.querySelector("dialog[open] select")?.value, windowsDefault: [...document.querySelectorAll("dialog[open] option")].some(o => o.textContent.startsWith("Windows default")), panel: !!document.querySelector("dialog[open] .settings-button") })`).then(JSON.parse);
  check("the settings dialog shows ASIO without a Windows default", dialog.driver === "ASIO" && !dialog.windowsDefault, JSON.stringify(dialog));
  check("…and the driver's own settings button when it has one", dialog.panel === asio.current.hasControlPanel);
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  await sleep(300);

  // Playback through ASIO.
  const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
  const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 2 });
  await app.send({ type: "clip.setNotes", id: c.id, notes: [60, 64, 67].map((pitch) => ({ pitch, start: 0, length: 4, velocity: 110 })) });
  await app.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
  await app.send({ type: "transport.seek", time: 0 });
  await app.send({ type: "transport.play" });
  await sleep(1500);
  await app.send({ type: "transport.stop" });
  const ticks = await app.evaluate("window.__ticks");
  const peak = Math.max(-100, ...ticks.map((x) => Math.max(...x.peakDb)));
  check("playback runs through ASIO, and the meters move", ticks.filter((x) => x.playing).length > 10 && peak > -40, `${ticks.length} ticks, peak ${peak.toFixed(1)} dB`);

  // Arming opens the interface's inputs; a second of recording makes a take.
  const audio = await app.send({ type: "track.add", kind: "audio" });
  const armed = await app.send({ type: "track.setArm", id: audio.id, on: true });
  let s = await state();
  check("arming a track opens the interface's inputs", armed.ok && s.inputs.length > 0 && !!s.tracks.find((x) => x.id === audio.id)?.input,
    armed.error ?? JSON.stringify(s.inputs.map((i) => i.name)));
  check("…the input is the ASIO interface itself", (await options()).current?.input === asio.current.device);
  if (armed.ok) {
    await app.send({ type: "transport.seek", time: 0 });
    const rec = await app.send({ type: "transport.record" });
    await sleep(1500);
    await app.send({ type: "transport.record" });
    await sleep(800);
    s = await state();
    const take = s.tracks.find((x) => x.id === audio.id)?.clips[0];
    check("recording through ASIO makes a take", rec.ok && take && take.length > 0.8, rec.error ?? JSON.stringify(take?.length));
    await app.send({ type: "track.setArm", id: audio.id, on: false });
  }
} catch (e) {
  if (e !== "skip") throw e;
} finally {
  // Back to how this machine was set up.
  const c = before.current;
  const restored = await app.send({ type: "audio.set", driver: c.driver, followSystem: c.followsSystem, ...(c.followsSystem ? {} : { device: c.device }), input: c.input ?? "" });
  const after = (await options()).current;
  check("the audio settings are put back", restored.ok && after.driver === c.driver && after.device === c.device && after.followsSystem === c.followsSystem,
    JSON.stringify(after));
  await app.send({ type: "project.new", discardChanges: true });
  app.close();
}
