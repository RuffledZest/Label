import { fileURLToPath } from "node:url";
// Audio settings panel. Restores the user's original audio settings at the end.
// Usage: node settings-test.mjs <exe>   (launches and kills the app itself)
import { execSync, spawn } from "node:child_process";
import { connect, sleep } from "./cdp.mjs";

const exe = process.argv[2];
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const env = { ...process.env, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: "--remote-debugging-port=9222" };
const kill = () => { try { execSync("taskkill /F /IM Label.exe", { stdio: "ignore" }); } catch {} };
const launch = async () => { spawn(exe, [], { env, detached: true, stdio: "ignore" }).unref(); await sleep(8000); return connect(); };
void fileURLToPath;

kill(); await sleep(1000);
let app = await launch();
const options = async () => (await app.send({ type: "audio.options" })).options;
const original = await options();
const restore = original.current
  ? { driver: original.driver, followSystem: original.current.followsSystem, device: original.current.device,
      sampleRate: original.current.sampleRate, bufferSize: original.current.bufferSize }
  : { driver: original.driver, followSystem: true };

try {
  check("lists the Windows drivers", original.drivers.length >= 1 && original.drivers.includes("Windows Audio"), original.drivers.join(" | "));
  check("lists outputs and the Windows default", original.outputs.length >= 1 && original.outputs.includes(original.systemDefault),
        `${original.outputs.length} outputs, default ${original.systemDefault}`);

  // Ctrl+, opens the panel.
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: ",", code: "Comma", windowsVirtualKeyCode: 188, modifiers: 2 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: ",", code: "Comma", windowsVirtualKeyCode: 188, modifiers: 2 });
  await sleep(700);
  check("Ctrl+, opens Audio Settings", (await app.evaluate("document.querySelector('dialog[open] h2')?.textContent")) === "Audio Settings");

  // Choose a different buffer size through the select, like a user.
  const sizes = original.bufferSizes;
  const target = sizes.find((s) => s !== original.current?.bufferSize && s >= 256) ?? sizes[0];
  await app.evaluate(`(() => { const s = [...document.querySelectorAll('dialog[open] select')][3];
    s.value = "${target}"; s.dispatchEvent(new Event("change", { bubbles: true })); return true; })()`);
  await sleep(1500);
  let now = await options();
  check("buffer size changes from the panel", now.current?.bufferSize === target, `wanted ${target}, got ${now.current?.bufferSize}`);

  // Pick a specific output: Label stops following Windows.
  const specific = original.outputs.find((o) => o !== original.systemDefault) ?? original.outputs[0];
  check("choose a specific output", (await app.send({ type: "audio.set", followSystem: false, device: specific })).ok);
  now = await options();
  check("now on that device, not following Windows", now.current?.device === specific && now.current?.followsSystem === false, now.current?.device);

  // The choice survives a relaunch.
  app.close(); kill(); await sleep(1500);
  app = await launch();
  now = await options();
  check("the choice survives a relaunch", now.current?.device === specific && now.current?.followsSystem === false,
        `${now.current?.device} follows=${now.current?.followsSystem}`);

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
