// The end-to-end test driver's page side (ui/src/testing/testDriver.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { describeArgs, runScript, startTestDriver } from "../../ui/src/testing/testDriver.ts";

test("scripts run in the global scope and promises are awaited", async () => {
  assert.deepEqual(await runScript("1 + 2"), { value: 3 });
  assert.deepEqual(await runScript("Promise.resolve({ a: [1, 2] })"), { value: { a: [1, 2] } });
  assert.deepEqual(await runScript("var labelDriverProbe = 5; labelDriverProbe * 2"), { value: 10 });
  assert.equal((globalThis as Record<string, unknown>).labelDriverProbe, 5, "indirect eval: globals, as DevTools");
});

test("undefined comes back as null, errors as their message", async () => {
  assert.deepEqual(await runScript("undefined"), { value: null });
  const thrown = await runScript("null.x");
  assert.ok("error" in thrown && /TypeError/.test(String(thrown.error)), JSON.stringify(thrown));
  const rejected = await runScript("Promise.reject(new Error('nope'))");
  assert.ok("error" in rejected && /nope/.test(String(rejected.error)), JSON.stringify(rejected));
});

test("console arguments become one line", () => {
  assert.equal(describeArgs(["peaks", 3, { ok: true }]), 'peaks 3 {"ok":true}');
  const circular: Record<string, unknown> = {};
  circular.self = circular;
  assert.equal(describeArgs([circular]), "[object Object]");
});

test("does nothing without a driver address, or with one that isn't this machine", () => {
  // Would throw (no window, no WebSocket in Node) if it tried to connect.
  assert.doesNotThrow(() => startTestDriver(undefined));
  assert.doesNotThrow(() => startTestDriver("ws://example.com:9339"));
  assert.doesNotThrow(() => startTestDriver("ws://127.0.0.1.example.com:9339"));
});
