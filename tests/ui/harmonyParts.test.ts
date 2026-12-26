// A vocal track's Add Harmony… (ui/src/vocal/harmony.ts): the parts the dialog offers, and how the
// track's menu or the command finder asks for the dialog. The dialog sends the parts' ids in
// "track.addHarmony", and the engine (parts() in engine/daw/Harmony.cpp) adds only the ids it
// knows, so the window's list, the bridge's HarmonyPart type and the engine's list must hold the
// same ids. The engine's list and the type are read as text. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";

const { askForHarmony, harmonyAsked, HARMONY_PARTS } = await import("../../ui/src/vocal/harmony.ts");

const read = (path: string) => readFileSync(join(import.meta.dirname, "../..", path), "utf8");

/** The ids in parts() of engine/daw/Harmony.cpp: { "id", "Name", steps, pan }. */
function engineParts(): string[] {
  const body = /const std::vector<Part>& parts\(\)\s*\{([\s\S]*?)\n\}/.exec(read("engine/daw/Harmony.cpp"))?.[1];
  assert.ok(body, "parts() not found in engine/daw/Harmony.cpp");
  return [...body.matchAll(/\{\s*"(\w+)",\s*"[^"]*",\s*-?\d+,\s*-?[\d.]+f\s*\}/g)].map((m) => m[1]);
}

/** The members of `type HarmonyPart = "a" | "b" | …;` in ui/src/bridge/protocol.ts. */
function protocolParts(): string[] {
  const union = /export type HarmonyPart\s*=([^;]*);/.exec(read("ui/src/bridge/protocol.ts"))?.[1];
  assert.ok(union, "HarmonyPart not found in ui/src/bridge/protocol.ts");
  return [...union.matchAll(/"(\w+)"/g)].map((m) => m[1]);
}

test("the dialog offers each part once", () => {
  assert.ok(HARMONY_PARTS.length > 0);
  assert.equal(new Set(HARMONY_PARTS).size, HARMONY_PARTS.length);
});

test("the dialog offers the engine's parts, no more and no fewer", () => {
  const engine = engineParts();
  assert.ok(engine.length > 0, "no entries read from parts()");
  assert.deepEqual([...HARMONY_PARTS].sort(), [...engine].sort());
});

test("the bridge's HarmonyPart type names the same parts", () => {
  assert.deepEqual([...protocolParts()].sort(), [...HARMONY_PARTS].sort());
});

test("nothing is asked for until a track asks", () => {
  assert.equal(harmonyAsked.current(), null);
});

test("asking for a track tells each listener, and current() names the track", () => {
  const heard: (string | null)[] = [];
  const stopA = harmonyAsked.subscribe(() => heard.push(harmonyAsked.current()));
  const stopB = harmonyAsked.subscribe(() => heard.push(harmonyAsked.current()));
  askForHarmony("t1");
  assert.deepEqual(heard, ["t1", "t1"]);
  assert.equal(harmonyAsked.current(), "t1");
  stopA();
  stopB();
  askForHarmony(null);
});

test("asking with no track closes the dialog", () => {
  askForHarmony("t2");
  let calls = 0;
  const stop = harmonyAsked.subscribe(() => calls++);
  askForHarmony(null);
  assert.equal(calls, 1);
  assert.equal(harmonyAsked.current(), null);
  stop();
});

test("a listener that stopped hears nothing more, and the others still do", () => {
  let a = 0;
  let b = 0;
  const stopA = harmonyAsked.subscribe(() => a++);
  const stopB = harmonyAsked.subscribe(() => b++);
  askForHarmony("t3");
  stopA();
  askForHarmony("t4");
  assert.deepEqual([a, b], [1, 2]);
  stopA(); // stopping twice does no harm
  askForHarmony(null);
  assert.deepEqual([a, b], [1, 3]);
  stopB();
});
