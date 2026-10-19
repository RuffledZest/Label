// Minimal DevTools client for driving the running app. Usage: import { connect } from "./cdp.mjs"
export async function connect(port = 9222) {
  let pages = [];
  for (let i = 0; i < 40 && !pages.some((p) => p.type === "page"); i++) {
    try { pages = await (await fetch(`http://127.0.0.1:${port}/json`)).json(); } catch {}
    if (!pages.some((p) => p.type === "page")) await new Promise((r) => setTimeout(r, 250));
  }
  const page = pages.find((p) => p.type === "page");
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((r) => ws.addEventListener("open", r));
  let id = 0;
  const pending = new Map();
  const logs = [];
  ws.addEventListener("message", (e) => {
    const m = JSON.parse(e.data);
    if (m.id && pending.has(m.id)) { pending.get(m.id)(m); pending.delete(m.id); }
    if (m.method === "Runtime.consoleAPICalled") logs.push(m.params.type + ": " + m.params.args.map((a) => a.value ?? a.description).join(" "));
    if (m.method === "Runtime.exceptionThrown") logs.push("EXCEPTION: " + (m.params.exceptionDetails.exception?.description ?? m.params.exceptionDetails.text));
  });
  const call = (method, params = {}) => new Promise((r) => { const i = ++id; pending.set(i, r); ws.send(JSON.stringify({ id: i, method, params })); });
  await call("Runtime.enable");
  // Wait for the page's bridge, so a slow start doesn't fail the first command.
  for (let i = 0; i < 100; i++) {
    const r = await call("Runtime.evaluate", { expression: "!!window.__JUCE__?.backend", returnByValue: true });
    if (r.result?.result?.value) break;
    await new Promise((res) => setTimeout(res, 100));
  }
  const evaluate = async (expression) => {
    const r = await call("Runtime.evaluate", { expression, returnByValue: true, awaitPromise: true });
    if (r.result.exceptionDetails) throw new Error(r.result.exceptionDetails.exception?.description ?? r.result.exceptionDetails.text);
    return r.result.result.value;
  };
  // Sends an engine command through JUCE's native-function protocol and awaits the reply.
  const send = (command) => evaluate(`new Promise((resolve) => {
    const b = window.__JUCE__.backend;
    const id = 900000 + Math.floor(Math.random() * 99999);
    const token = b.addEventListener("__juce__complete", ({ promiseId, result }) => {
      if (promiseId === id) { b.removeEventListener(token); resolve(result); }
    });
    b.emitEvent("__juce__invoke", { name: "label_invoke", params: [${JSON.stringify(command)}], resultId: id });
  })`);
  const screenshot = async (path) => {
    const s = await call("Page.captureScreenshot", { format: "png" });
    (await import("node:fs")).writeFileSync(path, Buffer.from(s.result.data, "base64"));
  };
  return { evaluate, send, call, screenshot, logs, close: () => ws.close(), url: page.url };
}
export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
