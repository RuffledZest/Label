// The end-to-end driver's console lines and script results at their edges
// (ui/src/testing/testDriver.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { describeArgs, runScript } from "../../ui/src/testing/testDriver.ts";

test("an error in a console line is its stack, or its message when it has none", () => {
  const withStack = new Error("boom");
  assert.equal(describeArgs([withStack]), withStack.stack);
  const noStack = new Error("quiet");
  noStack.stack = undefined;
  assert.equal(describeArgs(["failed:", noStack]), "failed: quiet");
});

test("values JSON can't write still show: undefined, functions, symbols, big integers", () => {
  assert.equal(describeArgs([undefined]), "undefined");
  assert.equal(describeArgs([() => 1]), "() => 1");
  assert.equal(describeArgs([Symbol("s")]), "Symbol(s)");
  assert.equal(describeArgs([10n]), "10", "JSON.stringify throws on a BigInt: String() is used");
  assert.equal(describeArgs([null, 0, false]), "null 0 false");
  assert.equal(describeArgs([]), "");
});

test("a script that throws something other than an Error reports it as text", async () => {
  assert.deepEqual(await runScript("throw 'plain'"), { error: "plain" });
  assert.deepEqual(await runScript("Promise.reject(42)"), { error: "42" });
});

test("an error without a stack is its name and message alone", async () => {
  const evaluate = () => {
    const e = new RangeError("too far");
    e.stack = undefined;
    throw e;
  };
  assert.deepEqual(await runScript("ignored", evaluate), { error: "RangeError: too far" });
});

test("an error with a stack gives the message first, then the stack", async () => {
  const thrown = await runScript("throw new TypeError('bad type')");
  assert.ok("error" in thrown);
  const [first, ...rest] = String(thrown.error).split("\n");
  assert.equal(first, "TypeError: bad type");
  assert.ok(rest.length > 0, "the stack follows on its own lines");
});

test("the evaluator given is used, and its value comes back as it is", async () => {
  const seen: string[] = [];
  const result = await runScript("probe", (code) => {
    seen.push(code);
    return { tracks: 3 };
  });
  assert.deepEqual(seen, ["probe"]);
  assert.deepEqual(result, { value: { tracks: 3 } });
  assert.deepEqual(await runScript("x", () => 0), { value: 0 }, "falsy values aren't turned to null");
  assert.deepEqual(await runScript("x", () => false), { value: false });
});
