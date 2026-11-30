// The runner side of Label's test hook (ui/src/testing/testDriver.ts): a debug build started with
// LABEL_TEST_DRIVER=ws://127.0.0.1:<port> connects out to this server, runs the scripts it sends
// and reports results, console output and uncaught errors. Used on Linux, where WebKitGTK has no
// DevTools port; on Windows (LABEL_E2E_DRIVER=hook) it runs beside WebView2's DevTools.
//
// A minimal WebSocket server (RFC 6455, text frames only) so the tests stay free of npm packages.
import http from "node:http";
import crypto from "node:crypto";

function frame(text) {
  const payload = Buffer.from(text, "utf8");
  const n = payload.length;
  const head = n < 126 ? Buffer.from([0x81, n]) : n < 65536 ? Buffer.from([0x81, 126, n >> 8, n & 255]) : Buffer.alloc(10);
  if (n >= 65536) {
    head[0] = 0x81;
    head[1] = 127;
    head.writeBigUInt64BE(BigInt(n), 2);
  }
  return Buffer.concat([head, payload]);
}

/** Splits incoming bytes into messages; returns the bytes not yet complete. */
function parse(buffer, onText, onClose, onPing) {
  let partial = [];
  while (buffer.length >= 2) {
    const fin = (buffer[0] & 0x80) !== 0;
    const opcode = buffer[0] & 0x0f;
    const masked = (buffer[1] & 0x80) !== 0;
    let length = buffer[1] & 0x7f;
    let offset = 2;
    if (length === 126) {
      if (buffer.length < 4) break;
      length = buffer.readUInt16BE(2);
      offset = 4;
    } else if (length === 127) {
      if (buffer.length < 10) break;
      length = Number(buffer.readBigUInt64BE(2));
      offset = 10;
    }
    const maskOffset = offset;
    if (masked) offset += 4;
    if (buffer.length < offset + length) break;
    const payload = Buffer.from(buffer.subarray(offset, offset + length));
    if (masked) for (let i = 0; i < payload.length; i++) payload[i] ^= buffer[maskOffset + (i % 4)];
    buffer = buffer.subarray(offset + length);

    if (opcode === 0x8) onClose();
    else if (opcode === 0x9) onPing(payload);
    else if (opcode === 0x1 || opcode === 0x0) {
      partial.push(payload);
      if (fin) {
        onText(Buffer.concat(partial).toString("utf8"));
        partial = [];
      }
    }
  }
  return buffer;
}

// One server and one page connection per port, shared by every connect() in this process: a
// suite may hold two handles at once (as it may with DevTools), but the page connects only once.
const hosts = new Map();

async function hostOn(port) {
  if (hosts.has(port)) return hosts.get(port);

  const host = { users: 0, socket: null, pending: new Map(), logLists: new Set(), nextId: 0, waiters: [] };
  const server = http.createServer((_, res) => res.writeHead(426).end());
  server.on("upgrade", (req, sock) => {
    const key = req.headers["sec-websocket-key"];
    if (!key || req.socket.remoteAddress?.replace("::ffff:", "") !== "127.0.0.1") return sock.destroy();
    const accept = crypto.createHash("sha1").update(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest("base64");
    sock.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
    host.socket?.destroy();
    host.socket = sock;
    sock.unref();
    let rest = Buffer.alloc(0);
    sock.on("data", (data) => {
      rest = parse(Buffer.concat([rest, data]),
        (text) => {
          const m = JSON.parse(text);
          if (m.log !== undefined) for (const logs of host.logLists) logs.push(m.log);
          else if (host.pending.has(m.id)) {
            host.pending.get(m.id)(m);
            host.pending.delete(m.id);
            if (host.pending.size === 0) sock.unref();
          }
        },
        () => sock.end(),
        (payload) => sock.write(Buffer.concat([Buffer.from([0x8a, payload.length]), payload])));
    });
    sock.on("close", () => {
      if (host.socket !== sock) return;
      host.socket = null;
      // Label went away mid-request (it quit or crashed): answer instead of waiting forever.
      for (const resolve of host.pending.values()) resolve({ error: "Label's page disconnected from the test hook." });
      host.pending.clear();
    });
    sock.on("error", () => {});
    for (const w of host.waiters.splice(0)) w();
  });
  await new Promise((resolve, reject) => server.once("error", reject).listen(port, "127.0.0.1", resolve));
  server.unref(); // a handle a suite forgot to close mustn't keep the tests running
  host.server = server;
  hosts.set(port, host);
  return host;
}

function release(port, host) {
  if (--host.users > 0) return;
  host.socket?.destroy();
  host.server.close();
  hosts.delete(port);
}

/**
 * Waits for Label's page to connect on `port` and returns the same interface as cdp.mjs's
 * connect(): evaluate, send, call, screenshot, logs, close. `call` and `screenshot` are handed
 * to `input` (xdotool on Linux, DevTools on Windows).
 */
export async function connectHook(port, input = {}, timeoutMs = 30000) {
  const host = await hostOn(port);
  host.users++;
  const logs = [];
  host.logLists.add(logs);
  const close = () => {
    host.logLists.delete(logs);
    release(port, host);
  };

  if (!host.socket) {
    const connected = await Promise.race([
      new Promise((r) => host.waiters.push(() => r(true))),
      new Promise((r) => setTimeout(() => r(false), timeoutMs)),
    ]);
    if (!connected) {
      close();
      throw new Error(`Label's page didn't connect to the test hook on port ${port}. Is it a debug build started with LABEL_TEST_DRIVER?`);
    }
  }

  const run = (expression) => new Promise((resolve) => {
    if (!host.socket) return resolve({ error: "Label's page isn't connected to the test hook (did the app close?)." });
    const i = ++host.nextId;
    host.pending.set(i, resolve);
    host.socket.ref();
    host.socket.write(frame(JSON.stringify({ id: i, expression })));
  });
  const evaluate = async (expression) => {
    const r = await run(expression);
    if (r.error !== undefined) throw new Error(r.error);
    return r.value;
  };

  // The same checks as cdp.mjs: wait for the bridge; a page without one isn't Label's.
  let bridge = false;
  for (let i = 0; i < 100 && !bridge; i++) {
    bridge = !!(await evaluate("!!window.__JUCE__?.backend"));
    if (!bridge) await new Promise((r) => setTimeout(r, 100));
  }
  if (!bridge) {
    close();
    throw new Error("The page that connected to the test hook isn't Label's.");
  }

  const send = (command) => evaluate(`new Promise((resolve) => {
    const b = window.__JUCE__.backend;
    const id = 900000 + Math.floor(Math.random() * 99999);
    const token = b.addEventListener("__juce__complete", ({ promiseId, result }) => {
      if (promiseId === id) { b.removeEventListener(token); resolve(result); }
    });
    b.emitEvent("__juce__invoke", { name: "label_invoke", params: [${JSON.stringify(command)}], resultId: id });
  })`);

  const call = async (method, params = {}) => {
    if (method === "Runtime.evaluate") {
      const r = await run(params.expression);
      return r.error !== undefined ? { result: { exceptionDetails: { text: r.error } } } : { result: { result: { value: r.value } } };
    }
    if (method === "Runtime.enable") return { result: {} };
    if (!input.call) throw new Error(`${method} isn't available through the test hook here.`);
    return input.call(method, params, evaluate);
  };
  const screenshot = async (path) => (input.screenshot ? input.screenshot(path) : undefined);

  return {
    evaluate, send, call, screenshot, logs, url: `ws://127.0.0.1:${port}`,
    close: () => { input.close?.(); close(); },
  };
}
