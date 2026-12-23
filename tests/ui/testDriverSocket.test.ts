// The end-to-end driver's connection to the test runner (ui/src/testing/testDriver.ts), with a
// stand-in WebSocket and window. Run: node --test tests/ui
import { test, mock, type TestContext } from "node:test";
import assert from "node:assert/strict";
import { startTestDriver } from "../../ui/src/testing/testDriver.ts";

const ADDRESS = "ws://127.0.0.1:9339";

class FakeSocket {
  static OPEN = 1;
  static made: FakeSocket[] = [];
  readyState = 0;
  sent: Record<string, unknown>[] = [];
  onmessage: ((e: { data: unknown }) => Promise<void>) | null = null;
  onclose: (() => void) | null = null;
  url: string;
  constructor(url: string) {
    this.url = url;
    FakeSocket.made.push(this);
  }
  send(text: string) {
    this.sent.push(JSON.parse(text));
  }
}

type Listener = (e: unknown) => void;
const methods = ["log", "info", "warn", "error"] as const;

/** Starts the driver against stand-ins; everything it replaced is put back when the test ends.
 *  The console methods it wraps are quiet recorders, so nothing reaches the test output. */
function start(t: TestContext) {
  const saved = { WebSocket: globalThis.WebSocket, window: (globalThis as Record<string, unknown>).window };
  const savedConsole = methods.map((m) => console[m]);
  const printed: [string, unknown[]][] = [];
  for (const m of methods) console[m] = (...args: unknown[]) => void printed.push([m, args]);
  const listeners = new Map<string, Listener>();
  FakeSocket.made = [];
  (globalThis as Record<string, unknown>).WebSocket = FakeSocket;
  (globalThis as Record<string, unknown>).window = { addEventListener: (type: string, f: Listener) => listeners.set(type, f) };
  t.after(() => {
    methods.forEach((m, i) => (console[m] = savedConsole[i]));
    (globalThis as Record<string, unknown>).WebSocket = saved.WebSocket;
    (globalThis as Record<string, unknown>).window = saved.window;
  });
  startTestDriver(ADDRESS);
  return { printed, listeners, socket: () => FakeSocket.made[FakeSocket.made.length - 1] };
}

test("starting connects once, to the address given", (t) => {
  start(t);
  assert.equal(FakeSocket.made.length, 1);
  assert.equal(FakeSocket.made[0].url, ADDRESS);
});

test("console output goes to the runner as one line each, and still to the console", (t) => {
  const { printed, socket } = start(t);
  socket().readyState = FakeSocket.OPEN;
  console.log("peaks", 3);
  console.info({ ok: true });
  console.warn("careful");
  console.error("broke");
  assert.deepEqual(socket().sent, [{ log: "log: peaks 3" }, { log: 'info: {"ok":true}' }, { log: "warn: careful" }, { log: "error: broke" }]);
  assert.deepEqual(printed, [["log", ["peaks", 3]], ["info", [{ ok: true }]], ["warn", ["careful"]], ["error", ["broke"]]]);
});

test("nothing is sent before the connection opens; the console still prints", (t) => {
  const { printed, socket } = start(t);
  console.log("too early");
  assert.deepEqual(socket().sent, []);
  assert.deepEqual(printed, [["log", ["too early"]]]);
});

test("uncaught errors and rejections are sent as exceptions", (t) => {
  const { listeners, socket } = start(t);
  socket().readyState = FakeSocket.OPEN;
  const error = new Error("render failed");
  listeners.get("error")!({ message: "Uncaught Error: render failed", error });
  listeners.get("error")!({ message: "Script error.", error: null });
  listeners.get("unhandledrejection")!({ reason: { code: 7 } });
  assert.deepEqual(socket().sent, [
    { log: `EXCEPTION: Uncaught Error: render failed\n${error.stack}` },
    { log: "EXCEPTION: Script error." },
    { log: 'EXCEPTION: {"code":7}' },
  ]);
});

test("a script from the runner runs, and its result goes back with the request's id", async (t) => {
  const { socket } = start(t);
  socket().readyState = FakeSocket.OPEN;
  await socket().onmessage!({ data: JSON.stringify({ id: 4, expression: "2 * 21" }) });
  await socket().onmessage!({ data: JSON.stringify({ id: 5, expression: "null.x" }) });
  await socket().onmessage!({ data: JSON.stringify({ id: 6, expression: "Promise.resolve(undefined)" }) });
  const [ok, failed, empty] = socket().sent;
  assert.deepEqual(ok, { id: 4, value: 42 });
  assert.equal(failed.id, 5);
  assert.match(String(failed.error), /^TypeError: /);
  assert.equal("value" in failed, false);
  assert.deepEqual(empty, { id: 6, value: null });
});

test("when the runner goes, the driver tries again 300 ms later and uses the new connection", (t) => {
  mock.timers.enable({ apis: ["setTimeout"] });
  t.after(() => mock.timers.reset());
  const { socket } = start(t);
  const first = socket();
  first.readyState = FakeSocket.OPEN;
  first.onclose!();
  console.log("while away");
  assert.deepEqual(first.sent, [], "nothing goes to a closed connection");
  mock.timers.tick(299);
  assert.equal(FakeSocket.made.length, 1, "not before 300 ms");
  mock.timers.tick(1);
  assert.equal(FakeSocket.made.length, 2);
  const second = socket();
  assert.equal(second.url, ADDRESS);
  second.readyState = FakeSocket.OPEN;
  console.log("back");
  assert.deepEqual(second.sent, [{ log: "log: back" }]);
  assert.deepEqual(first.sent, []);
  second.onclose!();
  mock.timers.tick(300);
  assert.equal(FakeSocket.made.length, 3, "and again, for as long as it takes");
});
