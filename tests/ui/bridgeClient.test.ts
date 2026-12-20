// The typed client for the WebView bridge (ui/src/bridge/client.ts), against a stand-in for the
// backend JUCE injects. The client keeps module state (pending replies, whether "ui.ready" was
// answered), so the tests run in order and each says what it leaves behind.
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";

type Listener = (payload: unknown) => void;
type Emitted = { eventId: string; payload: unknown };

/** A stand-in for window.__JUCE__.backend: records what's emitted, and lets a test fire events. */
function fakeBackend() {
  const listeners = new Map<string, Map<number, Listener>>();
  const emitted: Emitted[] = [];
  let next = 0;
  return {
    emitted,
    listenerCount: (eventId: string) => listeners.get(eventId)?.size ?? 0,
    fire(eventId: string, payload: unknown) {
      for (const fn of listeners.get(eventId)?.values() ?? []) fn(payload);
    },
    backend: {
      addEventListener(eventId: string, fn: Listener): [string, number] {
        const id = next++;
        if (!listeners.has(eventId)) listeners.set(eventId, new Map());
        listeners.get(eventId)!.set(id, fn);
        return [eventId, id];
      },
      removeEventListener([eventId, id]: [string, number]) {
        listeners.get(eventId)?.delete(id);
      },
      emitEvent(eventId: string, payload: unknown) {
        emitted.push({ eventId, payload });
      },
    },
  };
}

const win = {} as { __JUCE__?: unknown; chrome?: unknown };
(globalThis as { window?: unknown }).window = win;
const { isConnected, on, send, sendDroppedFiles } = await import("../../ui/src/bridge/client.ts");

const connect = (b: ReturnType<typeof fakeBackend>, functions = ["label_invoke"]) =>
  (win.__JUCE__ = { backend: b.backend, initialisationData: { __juce__functions: functions } });

/** The invoke the client emitted last: its command and the id its reply must carry. */
const lastInvoke = (b: ReturnType<typeof fakeBackend>) => {
  const e = b.emitted.at(-1)!;
  assert.equal(e.eventId, "__juce__invoke");
  return e.payload as { name: string; params: [{ type: string }]; resultId: number };
};

test("outside the app (no bridge) it isn't connected, and commands fail without throwing", async () => {
  win.__JUCE__ = undefined;
  assert.equal(isConnected(), false);
  assert.deepEqual(await send({ type: "ui.ready" }), { ok: false, error: "Not running inside the app" });
});

test("a bridge without Label's function isn't connected either", async () => {
  const b = fakeBackend();
  connect(b, ["something_else"]);
  assert.equal(isConnected(), false);
  assert.deepEqual(await send({ type: "ui.ready" }), { ok: false, error: "Not running inside the app" });
  assert.equal(b.emitted.length, 0);
});

// The app's bridge from here on: the client listens for replies on the first bridge it sends
// through, and in the app that bridge never changes.
const app = fakeBackend();

test("with Label's function in the bridge it is connected", () => {
  connect(app);
  assert.equal(isConnected(), true);
});

test("commands wait until \"ui.ready\" has been answered, then go out in order", async () => {
  const b = app;
  let played: unknown;
  const play = send({ type: "transport.play" }).then((r) => (played = r));
  await new Promise((r) => setTimeout(r, 10));
  // Nothing goes out before ui.ready: JUCE drops replies while the WebView is hidden.
  assert.equal(b.emitted.length, 0);

  const ready = send({ type: "ui.ready" });
  const readyCall = lastInvoke(b);
  assert.equal(readyCall.name, "label_invoke");
  assert.deepEqual(readyCall.params, [{ type: "ui.ready" }]);
  b.fire("__juce__complete", { promiseId: readyCall.resultId, result: { ok: true } });
  assert.deepEqual(await ready, { ok: true });

  // Now the waiting command goes out, and its reply comes back to it.
  await new Promise((r) => setTimeout(r, 0));
  const playCall = lastInvoke(b);
  assert.deepEqual(playCall.params, [{ type: "transport.play" }]);
  assert.equal(played, undefined);
  b.fire("__juce__complete", { promiseId: playCall.resultId, result: { ok: true } });
  await play;
  assert.deepEqual(played, { ok: true });
});
// Left behind: "ui.ready" has been answered, so later commands go out at once.

test("each reply reaches the command it answers, whatever order they come in", async () => {
  const b = app;
  const first = send({ type: "transport.play" });
  await new Promise((r) => setTimeout(r, 0));
  const firstCall = lastInvoke(b);
  const second = send({ type: "transport.stop" });
  await new Promise((r) => setTimeout(r, 0));
  const secondCall = lastInvoke(b);
  assert.notEqual(firstCall.resultId, secondCall.resultId);

  b.fire("__juce__complete", { promiseId: secondCall.resultId, result: { ok: true, which: "stop" } });
  b.fire("__juce__complete", { promiseId: firstCall.resultId, result: { ok: true, which: "play" } });
  assert.deepEqual(await first, { ok: true, which: "play" });
  assert.deepEqual(await second, { ok: true, which: "stop" });
});

test("a reply for a command nobody is waiting for is ignored", async () => {
  const b = app;
  const pending = send({ type: "transport.stop" });
  await new Promise((r) => setTimeout(r, 0));
  const call = lastInvoke(b);
  b.fire("__juce__complete", { promiseId: 9999, result: { ok: false } });
  b.fire("__juce__complete", { promiseId: call.resultId, result: { ok: true } });
  // A second reply with the same id changes nothing.
  b.fire("__juce__complete", { promiseId: call.resultId, result: { ok: false } });
  assert.deepEqual(await pending, { ok: true });
});

test("subscribing to an engine event passes its payloads on until unsubscribed", () => {
  const seen: unknown[] = [];
  const off = on("transport.tick", (p) => seen.push(p));
  assert.equal(app.listenerCount("transport.tick"), 1);
  app.fire("transport.tick", { playing: true });
  app.fire("transport.tick", { playing: false });
  off();
  assert.equal(app.listenerCount("transport.tick"), 0);
  app.fire("transport.tick", { playing: true });
  assert.deepEqual(seen, [{ playing: true }, { playing: false }]);
});

test("subscribing without a bridge does nothing, and its unsubscribe is safe to call", () => {
  win.__JUCE__ = undefined;
  try {
    const off = on("transport.tick", () => assert.fail("no bridge, no events"));
    off();
  } finally {
    connect(app);
  }
});

test("dropped files go to WebView2 with their place, only inside the app", () => {
  const posts: { message: string; objects: unknown }[] = [];
  const files = { length: 1 } as unknown as FileList;
  win.chrome = { webview: { postMessageWithAdditionalObjects: (message: string, objects: unknown) => posts.push({ message, objects }) } };
  try {
    assert.equal(sendDroppedFiles(files, { trackId: "3", time: 2.5 }), true);
    assert.equal(posts.length, 1);
    assert.deepEqual(JSON.parse(posts[0].message), { eventId: "label.drop", payload: { trackId: "3", time: 2.5 } });
    assert.equal(posts[0].objects, files);

    // Not inside the app (no Label function): nothing is posted.
    connect(app, []);
    assert.equal(sendDroppedFiles(files, { time: 0 }), false);
    assert.equal(posts.length, 1);
  } finally {
    connect(app);
    win.chrome = undefined;
  }
  // A plain browser has no WebView2.
  assert.equal(sendDroppedFiles(files, { time: 0 }), false);
});
