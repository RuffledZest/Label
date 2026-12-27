// The size of everything in the window (engine/daw/UiSize.h, ui/src/settings/uiSize.ts): the keys,
// the setting, and that clicks still land where they should. Nothing is saved in tests.
// Usage: node ui-size-test.mjs <exe>   (launches and kills the app itself)
import { spawn } from "node:child_process";
import { connect, debugEnv, shot, sleep } from "./cdp.mjs";
import { kill } from "./platform.mjs";

kill();
await sleep(1000);
spawn(process.argv[2], [], { env: debugEnv, detached: true, stdio: "ignore" }).unref();
await sleep(8000);
const app = await connect();
await app.send({ type: "project.recover", restore: false });
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const waitFor = async (fn, ms = 4000) => {
  for (let t = 0; t < ms; t += 50) {
    if (await fn()) return true;
    await sleep(50);
  }
  return false;
};
const width = () => app.evaluate("window.innerWidth");
const key = async (k, code, vk) => {
  await app.call("Input.dispatchKeyEvent", { type: "keyDown", key: k, code, windowsVirtualKeyCode: vk, modifiers: 2 });
  await app.call("Input.dispatchKeyEvent", { type: "keyUp", key: k, code, windowsVirtualKeyCode: vk, modifiers: 2 });
  await sleep(300);
};
const escape = async () => {
  for (const type of ["keyDown", "keyUp"]) await app.call("Input.dispatchKeyEvent", { type, key: "Escape", code: "Escape", windowsVirtualKeyCode: 27 });
  await sleep(400);
};
const size = () => app.send({ type: "ui.getSize" });
const near = (a, b) => Math.abs(a - b) <= 2;

await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "ui.setSize", percent: 100 });
await sleep(300);
const full = await width();
check("starts at 100%", (await size()).percent === 100, `${full} px wide`);

await key("=", "Equal", 187);
check("Ctrl+= draws everything a step larger", (await size()).percent === 110 && (await waitFor(async () => near(await width(), full / ((await size()).shown / 100)))), `${await width()} px, ${JSON.stringify(await size())}`);

await key("-", "Minus", 189);
await key("-", "Minus", 189);
check("Ctrl+- a step smaller", (await size()).percent === 90 && (await waitFor(async () => near(await width(), full / 0.9))), `${await width()} px`);
await shot(app, "ui-size-90");

await key("0", "Digit0", 48);
check("Ctrl+0 puts it back", (await size()).percent === 100 && (await waitFor(async () => (await width()) === full)), `${await width()} px`);

// Keys the browser would act on (print, find): kept from it, but a command put on one still runs.
const keysBefore = (await app.send({ type: "keys.get" })).bindings ?? {};
await app.evaluate(`window.__prevented = null; window.addEventListener("keydown", (e) => { window.__prevented = e.defaultPrevented; }); true`);
await key("g", "KeyG", 71);
check("Ctrl+G does nothing in the browser either", (await app.evaluate("window.__prevented")) === true);
await key(",", "Comma", 188);
await waitFor(() => app.evaluate("!!document.querySelector('#settings-tab-shortcuts')"), 20000);
await app.evaluate("document.getElementById('settings-tab-shortcuts').click(); true");
await waitFor(() => app.evaluate("!!document.querySelector('[data-command=toggleMixer]')"));
await app.evaluate(`document.querySelector("[data-command=toggleMixer] button").click(); true`);
await sleep(200);
await key("g", "KeyG", 71);
await escape();
await key("g", "KeyG", 71);
check("a command moved to Ctrl+G runs", await waitFor(() => app.evaluate("!!document.querySelector('.mixer')")), JSON.stringify((await app.send({ type: "keys.get" })).bindings));
await app.evaluate("document.querySelector('.mixer .icon-button:not(.help-button)')?.click(); true");
await app.send({ type: "keys.set", bindings: keysBefore });

// The page always keeps the room it needs.
const large = await app.send({ type: "ui.setSize", percent: 200 });
await waitFor(async () => (await width()) < full);
check("200% in a window too small for it: as large as fits", large.ok && large.percent === 200 && large.shown >= 100 && large.shown < 200 && (await width()) >= 958, `${JSON.stringify(large)}, ${await width()} px`);
check("nothing is cut off at the right", await waitFor(() => app.evaluate("document.documentElement.scrollWidth <= window.innerWidth")));

// The setting, and a click where the page says a thing is.
await key(",", "Comma", 188);
await waitFor(() => app.evaluate("!!document.querySelector('#settings-tab-language')"), 20000);
await app.evaluate("document.getElementById('settings-tab-language').click(); true");
await waitFor(() => app.evaluate("!!document.querySelector('[data-setting=ui-size]')"));
check("Settings shows the size, and says the window is too small for it", await waitFor(() => app.evaluate(`document.querySelector('[data-setting=ui-size]').value === "200" && document.querySelector('dialog[open] .settings-note')?.textContent.includes("${large.shown}%")`)));
await shot(app, "ui-size-settings");
await app.evaluate(`(() => { const s = document.querySelector("[data-setting=ui-size]"); s.value = "80"; s.dispatchEvent(new Event("change", { bubbles: true })); return true; })()`);
check("choosing 80% there", await waitFor(async () => (await size()).percent === 80 && near(await width(), full / 0.8)), `${await width()} px`);
await escape();

const added = await app.send({ type: "track.add", kind: "instrument" });
await waitFor(() => app.evaluate("!!document.querySelector('.track-header')"));
check("a track to click on", added.ok, added.error ?? "");
const at = await app.evaluate(`(() => { const r = [...document.querySelectorAll(".transport-bar button")].find((b) => b.textContent.trim() === "Mixer").getBoundingClientRect(); return { x: r.x + r.width / 2, y: r.y + r.height / 2 }; })()`);
await app.evaluate(`window.__at = null; window.addEventListener("pointerdown", (e) => { window.__at = [e.clientX, e.clientY]; }, { once: true, capture: true }); true`);
for (const type of ["mousePressed", "mouseReleased"]) await app.call("Input.dispatchMouseEvent", { type, x: at.x, y: at.y, button: "left", clickCount: 1 });
await sleep(400);
check("a click lands on what it is over", !!(await app.evaluate("!!document.querySelector('.mixer')")), JSON.stringify([at, await app.evaluate("window.__at")]));
await shot(app, "ui-size-80");
await app.evaluate("document.querySelector('.mixer .icon-button:not(.help-button)')?.click(); true");

const bad = await app.send({ type: "ui.setSize", percent: 1000 });
check("a size out of range is refused", !bad.ok, bad.error);

await app.send({ type: "ui.setSize", percent: 100 });
await sleep(400);
// Two fingers on a touchscreen, over a part that takes no gestures of its own.
await app.call("Emulation.setTouchEmulationEnabled", { enabled: true, maxTouchPoints: 2 });
// (Touch by touch: Input.synthesizePinchGesture does nothing in this window, with or without the fix.)
const fingers = (apart) => [{ x: 300 - apart, y: 20, id: 0 }, { x: 300 + apart, y: 20, id: 1 }];
await app.call("Input.dispatchTouchEvent", { type: "touchStart", touchPoints: fingers(20) });
for (let apart = 30; apart <= 150; apart += 10) {
  await app.call("Input.dispatchTouchEvent", { type: "touchMove", touchPoints: fingers(apart) });
  await sleep(16);
}
await app.call("Input.dispatchTouchEvent", { type: "touchEnd", touchPoints: [] });
await sleep(300);
const pinched = await app.evaluate("window.visualViewport.scale");
check("a pinch doesn't enlarge the page", pinched === 1, String(pinched));
await app.call("Emulation.setTouchEmulationEnabled", { enabled: false });
await app.send({ type: "project.new", discardChanges: true });
console.log(app.logs.filter((l) => /error|EXCEPTION/i.test(l)).join("\n") || "(no page errors)");
app.close();
kill();
