// Drives the running app. Usage: import { connect } from "./cdp.mjs"
//
// Windows: WebView2's DevTools port (a minimal DevTools client, below). Linux: Label's test hook
// (hook.mjs; WebKitGTK has no DevTools port), with real mouse and keys through xdotool
// (linux-input.mjs). LABEL_E2E_DRIVER=hook uses the hook on Windows too, with DevTools for input.
import os from "node:os";
import path from "node:path";
import { connectHook } from "./hook.mjs";

// The port Label's page is driven through. Not Chrome's usual 9222: a browser left open with
// remote debugging on (common for web work) would get the tests' clicks instead of Label.
export const port = Number(process.env.LABEL_CDP_PORT ?? 9339);
/** The test hook's port: the page connects out to it (ui/src/testing/testDriver.ts). */
export const hookPort = Number(process.env.LABEL_HOOK_PORT ?? port + 1);
export const useHook = process.platform !== "win32" || process.env.LABEL_E2E_DRIVER === "hook";
/** The Label Vocal plugin's window, hosted by Label (engine/plugin/LabelVocalEditor.cpp, debug builds). */
export const pluginPort = Number(process.env.LABEL_PLUGIN_CDP_PORT ?? port + 2);
/** Where Label writes each window refresh that described only the touched tracks and came out
    different from describing them all (Session::checkRefresh). run-all fails a suite that leaves
    anything in it. */
export const refreshCheckFile = process.env.LABEL_REFRESH_CHECK_FILE ?? path.join(os.tmpdir(), "label-e2e-refresh-check.txt");
/** Environment for launching Label so the tests can drive it. */
export const debugEnv = {
  ...process.env,
  WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: `--remote-debugging-port=${port}`,
  LABEL_PLUGIN_CDP_PORT: String(pluginPort),
  LABEL_REFRESH_CHECK_FILE: refreshCheckFile,
  LABEL_FORGET_PANELS: "1", // the browser starts closed, and how a test leaves it isn't saved
  ...(useHook ? { LABEL_TEST_DRIVER: `ws://127.0.0.1:${hookPort}` } : {}),
};
/** debugEnv without the refresh check, for timing (the check describes every track twice). */
export const timingEnv = Object.fromEntries(Object.entries(debugEnv).filter(([key]) => key !== "LABEL_REFRESH_CHECK_FILE"));

/** avoid: a page id not to connect to (a plugin window being replaced by a new one). */
export async function connect(atPort = port, { avoid, loaded = false } = {}) {
  if (!useHook) return connectCdp(atPort, avoid, loaded);
  if (process.platform === "win32") {
    const devTools = await connectCdp(atPort);
    return connectHook(hookPort, { call: devTools.call, screenshot: devTools.screenshot, close: devTools.close });
  }
  const { linuxInput } = await import("./linux-input.mjs");
  return connectHook(hookPort, linuxInput());
}

async function connectCdp(atPort, avoid, loaded) {
  // `loaded`: skip a WebView that hasn't navigated yet (about:blank), as a plugin window just opened.
  const usable = (p) => p.type === "page" && p.id !== avoid && !(loaded && p.url === "about:blank");
  let pages = [];
  let ws, page;
  // A page that is going away (a plugin window being closed) can be listed and never open: try
  // again rather than wait for it forever.
  for (let attempt = 0; attempt < 5 && !ws; attempt++) {
    pages = [];
    // Up to 30 s: a suite that starts its own Label right after a long run can wait that long.
    for (let i = 0; i < 120 && !pages.some(usable); i++) {
      try { pages = await (await fetch(`http://127.0.0.1:${atPort}/json`)).json(); } catch {}
      if (!pages.some(usable)) await new Promise((r) => setTimeout(r, 250));
    }
    page = pages.find(usable);
    if (!page) throw new Error(`No Label page on port ${atPort} (found: ${pages.map((p) => p.url).join(", ") || "nothing"}).`);
    const socket = new WebSocket(page.webSocketDebuggerUrl);
    const opened = await Promise.race([
      new Promise((r) => socket.addEventListener("open", () => r(true))),
      new Promise((r) => socket.addEventListener("error", () => r(false))),
      new Promise((r) => setTimeout(() => r(false), 5000)),
    ]);
    if (opened) ws = socket;
    else { try { socket.close(); } catch {} await new Promise((r) => setTimeout(r, 500)); }
  }
  if (!ws) throw new Error(`Couldn't connect to the page on port ${atPort}.`);
  let id = 0;
  const pending = new Map();
  const logs = [];
  ws.addEventListener("message", (e) => {
    const m = JSON.parse(e.data);
    if (m.id && pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); }
    if (m.method === "Runtime.consoleAPICalled") logs.push(m.params.type + ": " + m.params.args.map((a) => a.value ?? a.description).join(" "));
    if (m.method === "Runtime.exceptionThrown") logs.push("EXCEPTION: " + (m.params.exceptionDetails.exception?.description ?? m.params.exceptionDetails.text));
  });
  // A call that never returns hangs its suite until run-all ends it: say what it waits for, so the
  // log shows where (a WebView that isn't drawing never acknowledges input events).
  const call = (method, params = {}) => new Promise((r) => {
    const i = ++id;
    const slow = setTimeout(() => console.log(`WAIT  DevTools ${method} has had no answer for 30 s ${JSON.stringify(params).slice(0, 80)}`), 30000);
    pending.set(i, (m) => { clearTimeout(slow); r(m); });
    ws.send(JSON.stringify({ id: i, method, params }));
  });
  await call("Runtime.enable");
  // Wait for the page's bridge, so a slow start doesn't fail the first command. A page without
  // one isn't Label's: stop rather than click around in someone else's window.
  let bridge = false;
  for (let i = 0; i < 100 && !bridge; i++) {
    const r = await call("Runtime.evaluate", { expression: "!!window.__JUCE__?.backend", returnByValue: true });
    bridge = !!r.result?.result?.value;
    if (!bridge) await new Promise((res) => setTimeout(res, 100));
  }
  if (!bridge) { ws.close(); throw new Error(`The page on port ${atPort} (${page.url}) isn't Label's.`); }
  const evaluate = async (expression) => {
    const r = await call("Runtime.evaluate", { expression, returnByValue: true, awaitPromise: true });
    if (r.result.exceptionDetails) throw new Error(r.result.exceptionDetails.exception?.description ?? r.result.exceptionDetails.text);
    return r.result.result.value;
  };
  // Sends an engine command through JUCE's native-function protocol and awaits the reply.
  const send = async (command) => {
    const slow = setTimeout(() => console.log(`WAIT  Label hasn't answered ${command.type} for 30 s`), 30000);
    try { return await sendNow(command); } finally { clearTimeout(slow); }
  };
  const sendNow = (command) => evaluate(`new Promise((resolve) => {
    const b = window.__JUCE__.backend;
    const id = 900000 + Math.floor(Math.random() * 99999);
    const token = b.addEventListener("__juce__complete", ({ promiseId, result }) => {
      if (promiseId === id) { b.removeEventListener(token); resolve(result); }
    });
    b.emitEvent("__juce__invoke", { name: "label_invoke", params: [${JSON.stringify(command)}], resultId: id });
  })`);
  // The window keeps its WebView hidden until the UI reports ready (engine/app/MainComponent.cpp),
  // and JUCE drops replies (and the page draws nothing, so input events go unanswered) until then.
  // The UI's own client waits for that; the tests wait until a command is answered. A debug build
  // on a busy PC can take longer than run-all's launch pause: its first command then never
  // returned and the suite hung until run-all ended it.
  for (let i = 0; i < 60; i++) {
    const answered = await evaluate(`Promise.race([
      new Promise((resolve) => {
        const b = window.__JUCE__.backend;
        const id = 700000 + Math.floor(Math.random() * 99999);
        const token = b.addEventListener("__juce__complete", ({ promiseId }) => {
          if (promiseId === id) { b.removeEventListener(token); resolve(true); }
        });
        b.emitEvent("__juce__invoke", { name: "label_invoke", params: [{ type: "app.info" }], resultId: id });
      }),
      new Promise((resolve) => setTimeout(() => resolve(false), 1000)),
    ])`);
    if (answered) break;
    if (i === 59) throw new Error(`The page on port ${atPort} never answered a command (its window stayed hidden?).`);
  }
  const screenshot = async (path) => {
    // A window that isn't being drawn (minimised, the screen locked) never answers.
    let limit;
    const late = new Promise((_, reject) => { limit = setTimeout(() => reject(new Error("no answer for 20 s; is the window hidden?")), 20000); });
    const s = await Promise.race([call("Page.captureScreenshot", { format: "png" }), late]).finally(() => clearTimeout(limit));
    (await import("node:fs")).writeFileSync(path, Buffer.from(s.result.data, "base64"));
  };
  return { evaluate, send, call, screenshot, logs, close: () => ws.close(), url: page.url, id: page.id };
}
/** What sticks out of a toolbar or is cut off inside it, at each window width, as text ([] when it
 *  all fits). The width is set through DevTools and put back, so Windows only: [] elsewhere. */
export async function toolbarOverflow(app, selector, widths, onWidth = async () => {}) {
  if (useHook) return [];
  const out = [];
  try {
    for (const width of widths) {
      await app.call("Emulation.setDeviceMetricsOverride", { width, height: 800, deviceScaleFactor: 0, mobile: false });
      await sleep(300);
      out.push(...JSON.parse(await app.evaluate(`(() => {
        const bar = document.querySelector(${JSON.stringify(selector)});
        if (!bar) return JSON.stringify(["${width}: no " + ${JSON.stringify(selector)}]);
        const edge = bar.getBoundingClientRect();
        const bad = [];
        if (innerWidth !== ${width}) bad.push("${width}: the page is " + innerWidth + " wide");
        for (const e of bar.querySelectorAll("button, select, input")) {
          const r = e.getBoundingClientRect();
          if (!r.width) continue; // left out at this width
          const name = e.getAttribute("aria-label") ?? e.textContent;
          if (r.left < edge.left || r.right > edge.right + 0.5) bad.push("${width}: " + name + " sticks out");
          if (e.localName === "button" && (e.scrollWidth > e.clientWidth + 1 || e.scrollHeight > e.clientHeight + 1)) bad.push("${width}: " + name + " is cut off");
        }
        return JSON.stringify(bad);
      })()`)));
      await onWidth(width);
    }
  } finally {
    await app.call("Emulation.clearDeviceMetricsOverride");
    await sleep(300);
  }
  return out;
}
export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/** A screenshot for whoever reviews the change: written only when LABEL_E2E_SHOTS names a folder
 *  (tools/verify.mjs sets it), as <suite>-<name>.png. Ordinary runs skip it. */
export async function shot(app, name) {
  const dir = process.env.LABEL_E2E_SHOTS;
  if (!dir) return;
  const fs = await import("node:fs");
  const path = await import("node:path");
  fs.mkdirSync(dir, { recursive: true });
  const suite = path.basename(process.argv[1] ?? "suite", ".mjs").replace(/-test$/, "");
  try {
    await app.screenshot(path.join(dir, `${suite}-${name}.png`));
  } catch (e) {
    console.log(`(no screenshot ${name}: ${e.message})`);
  }
}
