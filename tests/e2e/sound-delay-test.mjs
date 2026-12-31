// The sound delay in the bottom bar (transport/DelayMeter, DelayPanel): calibrating plays a click and a
// flash follows it by what the slider says; the delay is kept for the output, and the playhead is held
// back by it while the song plays and stays where the ear was when it stops.
// Usage: node sound-delay-test.mjs   (app running with the DevTools port)
import { connect, shot, sleep } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const text = (sel) => app.evaluate(`document.querySelector(${JSON.stringify(sel)})?.textContent ?? null`);
const click = (js) => app.evaluate(`(() => { const e = ${js}; if (!e) throw new Error("not there"); e.click(); return true; })()`);
const button = (label) => `[...document.querySelectorAll(".delay-panel button")].find((b) => b.textContent === ${JSON.stringify(label)})`;
const key = async (k, code, windowsVirtualKeyCode) => {
  for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: k, code, windowsVirtualKeyCode });
};
const until = async (ready, ms = 5000) => {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await ready()) return true;
  return false;
};
/** The clock over the playhead's position, in seconds. */
const shown = async () => {
  const [, m, s] = (await text(".position-clock")).match(/(\d+):([\d.]+)/);
  return Number(m) * 60 + Number(s);
};

const device = (await app.send({ type: "app.info" })).audio;
if (!device) {
  console.log("SKIP  no sound output on this computer");
  process.exit(0);
}

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "audio.setDelay", ms: null });
await sleep(500);
try {
  check("the bottom bar shows the driver's delay", (await text(".status-delay")) === `Delay ${Math.round(device.outputLatencyMs)}${device.bluetooth ? "+" : ""} ms`, await text(".status-delay"));

  // ---- Calibrate
  await click(`document.querySelector(".status-delay")`);
  check("clicking it opens the panel", await until(async () => (await text(".delay-panel")) !== null));
  await shot(app, "panel");
  await click(button("Calibrate"));
  check("the click starts", await until(async () => (await text(".delay-flash")) === ""));
  await app.evaluate(`(() => {
    window.__flashes = []; let lit = false;
    window.__watch = setInterval(() => { const now = document.querySelector(".delay-flash")?.dataset.lit === "true"; if (now && !lit) window.__flashes.push(performance.now()); lit = now; }, 5);
    return true; })()`);
  await sleep(3000);
  const early = JSON.parse(await app.evaluate(`JSON.stringify(window.__flashes)`));
  check("a flash comes once per click", early.length >= 2 && early.slice(1).every((at, i) => Math.abs(at - early[i] - 1200) < 80), early.map(Math.round).join(" "));
  await shot(app, "calibrating");

  // Later by what the slider is moved: 60 steps of 5 ms.
  const before = parseInt(await text(".delay-slider output"));
  await app.evaluate(`(() => { const more = document.querySelector('.delay-slider [aria-label="5 ms more"]'); for (let i = 0; i < 60; i++) more.click(); return true; })()`);
  await sleep(200);
  const after = parseInt(await text(".delay-slider output"));
  check("the + button adds 5 ms", after === before + 300, `${before} to ${after}`);
  await app.evaluate(`(window.__flashes = [], true)`);
  await sleep(2800);
  const late = JSON.parse(await app.evaluate(`JSON.stringify(window.__flashes)`));
  const moved = (((late.at(-1) - early.at(-1)) % 1200) + 1200) % 1200;
  check("the flash comes later by as much", Math.abs(moved - 300) < 80, `${Math.round(moved)} ms`);
  await app.evaluate(`(clearInterval(window.__watch), true)`);

  await click(button("Use This Delay"));
  check("the delay is kept and shown", await until(async () => (await text(".status-delay")) === `Delay ${after} ms`), await text(".status-delay"));
  check("the engine has it for this output", (await app.send({ type: "app.info" })).audio.measuredDelayMs === after);
  await key("Escape", "Escape", 27);
  check("Escape closes the panel, back to its button", await until(() => app.evaluate(`!document.querySelector(".delay-panel") && document.activeElement.classList.contains("status-delay")`)));
  await app.evaluate(`(document.activeElement.blur(), true)`);

  // ---- The playhead
  await app.send({ type: "audio.setDelay", ms: 600 });
  await sleep(300);
  // The clock, frame by frame from the start.
  await app.evaluate(`(() => {
    window.__clock = []; const began = performance.now(); const el = document.querySelector(".position-clock");
    window.__watch = setInterval(() => { const [, m, s] = el.textContent.match(/(\\d+):([\\d.]+)/); window.__clock.push([performance.now() - began, m * 60 + Number(s)]); }, 10);
    return true; })()`);
  await key(" ", "Space", 32);
  await sleep(2500);
  const clock = JSON.parse(await app.evaluate(`(clearInterval(window.__watch), JSON.stringify(window.__clock))`));
  const start = clock.find(([, s]) => s > 0.02)?.[0] ?? Infinity;
  check("the playhead waits until the sound arrives", start > 550 && start < 1000, `${Math.round(start)} ms`);
  check("and never goes back", clock.every(([, s], i) => i === 0 || s >= clock[i - 1][1] - 0.035));
  await key(" ", "Space", 32);
  const atStop = await shown();
  await sleep(400);
  const stopped = await shown();
  check("stopping leaves it where the sound was", Math.abs(stopped - atStop) < 0.12 && stopped > 1, `${atStop} then ${stopped}`);
} finally {
  await app.send({ type: "transport.stop" });
  await app.send({ type: "audio.setDelay", ms: device.measuredDelayMs });
}
check("forgotten or put back as it was", (await app.send({ type: "app.info" })).audio.measuredDelayMs === device.measuredDelayMs);
app.close();
process.exit(0);
