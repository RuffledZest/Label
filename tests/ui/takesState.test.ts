// Takes while they record (ui/src/state/takes.ts): waveform points from transport ticks.
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { registerHooks } from "node:module";
import type { LiveTake } from "../../ui/src/bridge/protocol.ts";

// takes.ts imports "../bridge/client" without an extension, as Vite allows; Node needs ".ts".
// This hook adds it for extensionless relative imports inside ui/src (this test process only).
registerHooks({
  resolve(specifier, context, nextResolve) {
    const inUi = context.parentURL?.includes("/ui/src/");
    const bare = /^\.\.?\//.test(specifier) && !/\.[cm]?[jt]sx?$/.test(specifier);
    return nextResolve(inUi && bare ? `${specifier}.ts` : specifier, context);
  },
});

// A stand-in for the WebView bridge that JUCE injects. takes.ts subscribes when it loads, so the
// stand-in must be in place before the import below.
type Listener = (payload: unknown) => void;
const engineListeners = new Map<string, Listener[]>();
(globalThis as { window?: unknown }).window = {
  __JUCE__: {
    backend: {
      addEventListener(eventId: string, fn: Listener): [string, number] {
        const list = engineListeners.get(eventId) ?? [];
        list.push(fn);
        engineListeners.set(eventId, list);
        return [eventId, list.length - 1];
      },
      removeEventListener() {},
      emitEvent() {},
    },
  },
};

const { POINTS_PER_SECOND, takes } = await import("../../ui/src/state/takes.ts");

const tick = (recording: boolean, live?: LiveTake[]) =>
  (engineListeners.get("transport.tick") ?? []).forEach((fn) =>
    fn({ playing: true, recording, takes: live, position: 0, peakDb: [-60, -60] }),
  );

/** Each test starts with nothing recording, whatever ran before it. */
const fresh = () => tick(false);

test("it listens for transport ticks once, when it loads", () => {
  assert.equal(engineListeners.get("transport.tick")?.length, 1);
  assert.equal(POINTS_PER_SECOND, 20);
});

test("a track with no recording take has none", () => {
  fresh();
  assert.equal(takes.get("t1"), undefined);
  tick(true, []);
  tick(true);
  assert.equal(takes.get("t1"), undefined);
});

test("the first tick of a take gives its start, length and points", () => {
  fresh();
  tick(true, [{ track: "t1", start: 4, length: 0.1, from: 0, peaks: [0.2, 0.5] }]);
  assert.deepEqual(takes.get("t1"), { start: 4, length: 0.1, peaks: [0.2, 0.5] });
});

test("later ticks add their points from `from` and update the length", () => {
  fresh();
  tick(true, [{ track: "t1", start: 4, length: 0.1, from: 0, peaks: [0.2, 0.5] }]);
  tick(true, [{ track: "t1", start: 4, length: 0.2, from: 2, peaks: [0.7, 0.1] }]);
  tick(true, [{ track: "t1", start: 4, length: 0.25, from: 4, peaks: [0.3] }]);
  assert.deepEqual(takes.get("t1"), { start: 4, length: 0.25, peaks: [0.2, 0.5, 0.7, 0.1, 0.3] });
});

test("points sent again for the same place replace the earlier ones", () => {
  fresh();
  tick(true, [{ track: "t1", start: 0, length: 0.15, from: 0, peaks: [0.1, 0.2, 0.3] }]);
  tick(true, [{ track: "t1", start: 0, length: 0.2, from: 1, peaks: [0.9, 0.8, 0.4] }]);
  assert.deepEqual(takes.get("t1")?.peaks, [0.1, 0.9, 0.8, 0.4]);
});

test("a tick can move a take's start", () => {
  fresh();
  tick(true, [{ track: "t1", start: 2, length: 0.05, from: 0, peaks: [0.4] }]);
  tick(true, [{ track: "t1", start: 2.5, length: 0.1, from: 1, peaks: [0.6] }]);
  assert.equal(takes.get("t1")?.start, 2.5);
  assert.deepEqual(takes.get("t1")?.peaks, [0.4, 0.6]);
});

test("each track keeps its own take", () => {
  fresh();
  tick(true, [
    { track: "t1", start: 1, length: 0.05, from: 0, peaks: [0.1] },
    { track: "t2", start: 3, length: 0.05, from: 0, peaks: [0.9] },
  ]);
  tick(true, [{ track: "t2", start: 3, length: 0.1, from: 1, peaks: [0.8] }]);
  assert.deepEqual(takes.get("t1"), { start: 1, length: 0.05, peaks: [0.1] });
  assert.deepEqual(takes.get("t2"), { start: 3, length: 0.1, peaks: [0.9, 0.8] });
});

test("a tick that isn't recording clears every take", () => {
  fresh();
  tick(true, [
    { track: "t1", start: 1, length: 0.05, from: 0, peaks: [0.1] },
    { track: "t2", start: 3, length: 0.05, from: 0, peaks: [0.9] },
  ]);
  tick(false);
  assert.equal(takes.get("t1"), undefined);
  assert.equal(takes.get("t2"), undefined);
});

test("recording again starts a new take, not the old one's points", () => {
  fresh();
  tick(true, [{ track: "t1", start: 1, length: 0.1, from: 0, peaks: [0.1, 0.2] }]);
  tick(false);
  tick(true, [{ track: "t1", start: 8, length: 0.05, from: 0, peaks: [0.7] }]);
  assert.deepEqual(takes.get("t1"), { start: 8, length: 0.05, peaks: [0.7] });
});

test("subscribers hear every recording tick, and the stop only when takes were cleared", () => {
  fresh();
  let calls = 0;
  const stop = takes.subscribe(() => calls++);
  tick(false); // nothing recording: nothing to clear, no call
  assert.equal(calls, 0);
  tick(true); // recording with no take updates still tells subscribers
  tick(true, [{ track: "t1", start: 0, length: 0.05, from: 0, peaks: [0.5] }]);
  assert.equal(calls, 2);
  tick(false); // clears t1: one call
  assert.equal(calls, 3);
  tick(false); // already clear: no call
  assert.equal(calls, 3);
  stop();
});

test("a subscriber sees the take already updated when it is called", () => {
  fresh();
  const seen: (number[] | undefined)[] = [];
  const stop = takes.subscribe(() => seen.push(takes.get("t1")?.peaks.slice()));
  tick(true, [{ track: "t1", start: 0, length: 0.05, from: 0, peaks: [0.5] }]);
  tick(false);
  stop();
  assert.deepEqual(seen, [[0.5], undefined]);
});

test("a subscriber hears nothing once its cleanup has run; others still do", () => {
  fresh();
  let first = 0;
  let second = 0;
  const stopFirst = takes.subscribe(() => first++);
  const stopSecond = takes.subscribe(() => second++);
  tick(true);
  assert.equal(stopFirst(), undefined);
  tick(true);
  stopSecond();
  tick(true);
  assert.deepEqual([first, second], [1, 2]);
});
