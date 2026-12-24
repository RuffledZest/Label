import { fileURLToPath } from "node:url";
// Audio settings panel. Restores the user's original audio settings at the end.
// Usage: node settings-test.mjs <exe>   (launches and kills the app itself)
import { execSync, spawn } from "node:child_process";
import { connect, sleep, debugEnv } from "./cdp.mjs";
import { kill } from "./platform.mjs";

const exe = process.argv[2];
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const env = debugEnv;
const launch = async () => { spawn(exe, [], { env, detached: true, stdio: "ignore" }).unref(); await sleep(8000); return connect(); };
void fileURLToPath;

kill(); await sleep(1000);
let app = await launch();
const options = async () => (await app.send({ type: "audio.options" })).options;
const original = await options();
const restore = original.current
  ? { driver: original.driver, followSystem: original.current.followsSystem, device: original.current.device,
      sampleRate: original.current.sampleRate, bufferSize: original.current.bufferSize, outputPair: original.current.outputPair ?? 0 }
  : { driver: original.driver, followSystem: true };

try {
  const systemDriver = process.platform === "win32" ? "Windows Audio" : process.platform === "darwin" ? "CoreAudio" : "ALSA";
  check(`lists the system's drivers (${systemDriver})`, original.drivers.length >= 1 && original.drivers.includes(systemDriver), original.drivers.join(" | "));
  check("lists outputs and the system default", original.outputs.length >= 1 && original.outputs.includes(original.systemDefault),
        `${original.outputs.length} outputs, default ${original.systemDefault}`);

  // Ctrl+, opens the panel.
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: ",", code: "Comma", windowsVirtualKeyCode: 188, modifiers: 2 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: ",", code: "Comma", windowsVirtualKeyCode: 188, modifiers: 2 });
  await sleep(700);
  const opened = (await app.evaluate("document.querySelector('dialog[open] h2')?.textContent ?? null")) === "Settings";
  // If not: what the page had instead (dialogs, focus, the last key it saw on Linux).
  check("Ctrl+, opens Settings", opened, opened ? "" : await app.evaluate(`JSON.stringify({
    dialogs: [...document.querySelectorAll("dialog")].map((d) => (d.open ? "open: " : "") + (d.querySelector("h2")?.textContent ?? "?")),
    focus: document.activeElement?.tagName + "." + document.activeElement?.className, lastKey: window.__labelKeys ?? null })`));

  // Choose a different buffer size through the select, like a user.
  const sizes = original.bufferSizes;
  const target = sizes.find((s) => s !== original.current?.bufferSize && s >= 256) ?? sizes[0];
  // Found by its label: which selects the panel shows depends on the driver and device.
  await app.evaluate(`(() => { const s = [...document.querySelectorAll('dialog[open] .settings-row')].find((r) => r.querySelector('span')?.textContent === 'Buffer size')?.querySelector('select');
    s.value = "${target}"; s.dispatchEvent(new Event("change", { bubbles: true })); return true; })()`);
  await sleep(1500);
  let now = await options();
  // A driver may round the size (ALSA through PulseAudio does 512, not 256): then the panel says so.
  const bufferNote = await app.evaluate(`document.querySelector('dialog[open] p[role=status]')?.textContent ?? ""`);
  const rounded = process.platform !== "win32" && now.current?.bufferSize > 0 &&
    bufferNote.includes(`${now.current.bufferSize} samples`) && bufferNote.includes(`doesn't do ${target}`);
  check("buffer size changes from the panel (or the panel says what the driver chose)", now.current?.bufferSize === target || rounded,
    `wanted ${target}, got ${now.current?.bufferSize}${bufferNote ? `; "${bufferNote}"` : ""}`);

  // Windows' own sound effects (Dolby and the like): skipped, and the choice reopens the output.
  if (process.platform === "win32" && typeof now.rawOutput === "boolean") {
    const box = `[...document.querySelectorAll('dialog[open] .settings-row')].find((r) => r.querySelector('span')?.textContent === 'Sound effects')?.querySelector('input')`;
    check("the box shows whether they're skipped", (await app.evaluate(`${box}.checked`)) === now.rawOutput);
    const was = now.rawOutput;
    await app.evaluate(`${box}.click(); true`);
    await sleep(1500);
    now = await options();
    check("it can be changed, and the output still plays", now.rawOutput === !was && !!now.current && now.current.bufferSize > 0, JSON.stringify([now.rawOutput, now.current?.device]));
    check("...and back", (await app.send({ type: "audio.set", rawOutput: was })).ok && (await options()).rawOutput === was);
    now = await options();
  }

  // Pick a specific output: Label stops following Windows.
  const specific = original.outputs.find((o) => o !== original.systemDefault) ?? original.outputs[0];
  check("choose a specific output", (await app.send({ type: "audio.set", followSystem: false, device: specific })).ok);
  now = await options();
  check("now on that device, not following Windows", now.current?.device === specific && now.current?.followsSystem === false, now.current?.device);

  // Switching outputs while a song plays: it carries on, on the new output, with sound.
  await app.send({ type: "project.new", discardChanges: true });
  const synth = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
  const notes = await app.send({ type: "clip.addMidi", trackId: synth.id, start: 0, length: 8 });
  await app.send({ type: "clip.setNotes", id: notes.id, notes: [60, 64, 67].map((pitch) => ({ pitch, start: 0, length: 16, velocity: 100 })) });
  await app.evaluate(`window.__ticks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__ticks.push(t)); true`);
  await app.send({ type: "transport.seek", time: 0 });
  await app.send({ type: "transport.play" });
  await sleep(600);
  const switched = await app.send({ type: "audio.set", followSystem: true });
  // A new device (here maybe a new sample rate) takes Tracktion a moment to restart on; the
  // song then carries on from where it was.
  const switchedAt = await app.evaluate("window.__ticks.length");
  let ticks = [];
  for (const end = Date.now() + 4000; Date.now() < end; await sleep(200)) {
    ticks = (await app.evaluate("window.__ticks")).slice(switchedAt);
    if (ticks.length > 2 && ticks[ticks.length - 1].position > ticks[0].position + 0.5) break;
  }
  const moved = ticks.length > 2 && ticks[ticks.length - 1].position > ticks[0].position + 0.5;
  check("switching output while playing keeps playing, with sound", switched.ok && moved && Math.max(-100, ...ticks.map((t) => Math.max(...t.peakDb))) > -40,
    `${switched.error ?? ""} ${ticks.length} ticks, ${ticks[0]?.position?.toFixed(2)} -> ${ticks[ticks.length - 1]?.position?.toFixed(2)} s`);
  await app.send({ type: "transport.stop" });
  await app.send({ type: "project.new", discardChanges: true });
  check("…and back to the chosen output", (await app.send({ type: "audio.set", followSystem: false, device: specific })).ok && (await options()).current?.device === specific);

  // The choice survives a relaunch.
  app.close(); kill(); await sleep(1500);
  app = await launch();
  now = await options();
  check("the choice survives a relaunch", now.current?.device === specific && now.current?.followsSystem === false,
        `${now.current?.device} follows=${now.current?.followsSystem}`);

  // A device with more than two outputs: the song plays through the pair chosen as main outputs.
  // (On the original device: it may have more outputs than the one chosen above.)
  if (original.current) await app.send({ type: "audio.set", ...restore });
  now = await options();
  if (now.current?.outputPairs.length > 1) {
    const r = await app.send({ type: "audio.set", outputPair: 1 });
    await app.send({ type: "project.new", discardChanges: true });
    const t = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
    const c = await app.send({ type: "clip.addMidi", trackId: t.id, start: 0, length: 2 });
    await app.send({ type: "clip.setNotes", id: c.id, notes: [{ pitch: 60, start: 0, length: 4, velocity: 110 }] });
    await app.evaluate(`window.__pairTicks = []; window.__JUCE__.backend.addEventListener("transport.tick", (t) => window.__pairTicks.push(t)); true`);
    await app.send({ type: "transport.seek", time: 0 });
    await app.send({ type: "transport.play" });
    await sleep(1200);
    await app.send({ type: "transport.stop" });
    const ticks = await app.evaluate("window.__pairTicks");
    const peak = Math.max(-100, ...ticks.map((x) => Math.max(...x.peakDb)));
    check("main outputs 3-4: the song plays through them", r.ok && (await options()).current?.outputPair === 1 && peak > -40, `peak ${peak.toFixed(1)} dB`);
    const back = await app.send({ type: "audio.set", outputPair: 0 });
    check("…and back to 1-2", back.ok && (await options()).current?.outputPair === 0);
    await app.send({ type: "project.new", discardChanges: true });
  }

  // Exclusive mode, then back.
  const exclusive = original.drivers.find((d) => d.includes("Exclusive"));
  if (exclusive) {
    const before = await options();
    const r = await app.send({ type: "audio.set", driver: exclusive });
    now = await options();
    check("exclusive mode opens on the chosen device, or explains and keeps the previous driver playing",
          (r.ok && now.driver === exclusive && now.current?.device === before.current?.device) ||
          (!r.ok && now.driver === before.driver && now.current?.device === before.current?.device),
          r.ok ? `opened on ${now.current?.device}` : `kept ${now.driver} on ${now.current?.device}`);
  }
} finally {
  const r = await app.send({ type: "audio.set", ...restore });
  const back = await options();
  console.log(`restored audio settings: ${r.ok ? "ok" : r.error}  (${back.driver}, ${back.current?.device}, follows=${back.current?.followsSystem}, ${back.current?.bufferSize} samples)`);
  console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
  app.close();
  kill();
}
