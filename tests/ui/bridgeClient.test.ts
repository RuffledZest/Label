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
const { isConnected, on, send } = await import("../../ui/src/bridge/client.ts");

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

test("with Label's function in the bridge it is connected", () => {
  connect(fakeBackend());
  assert.equal(isConnected(), true);
});
