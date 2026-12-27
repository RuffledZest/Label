// The events the engine sends the window (Events in ui/src/bridge/protocol.ts) against what the
// engine emits and what the window listens to. TypeScript checks the window's on("...") names
// against Events, but not the engine's: an event renamed there would never arrive, and nothing
// would say so. The engine's emit ("...") and emitJson (...) calls in engine/ and the window's
// on("...") calls in ui/src are read as text. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";

const root = join(import.meta.dirname, "../..");
const files = (dir: string, pattern: RegExp): string[] =>
  readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
    e.isDirectory() ? files(join(dir, e.name), pattern) : pattern.test(e.name) ? [join(dir, e.name)] : [],
  );

/** The keys of `export type Events = { ... };`. */
const protocol = readFileSync(join(root, "ui/src/bridge/protocol.ts"), "utf8");
const body = /export type Events = \{([\s\S]*?)\n\};/.exec(protocol)?.[1] ?? "";
const events = new Set([...body.matchAll(/^\s*"([\w.]+)":/gm)].map((m) => m[1]));

/** The names the engine sends: emit ("x", ...) by Bridge, Session, the assistant and
    PluginBridge, and emitJson (...), whose name can be chosen in the call (a ? "a" : "b"). */
const sent = new Map<string, string[]>();
for (const file of files(join(root, "engine"), /\.(cpp|h|mm)$/)) {
  const code = readFileSync(file, "utf8");
  const where = file.slice(root.length + 1).replaceAll("\\", "/");
  const names = [...code.matchAll(/\bemit\s*\(\s*"([\w.]+)"/g)].map((m) => m[1]);
  for (const [, args] of code.matchAll(/\bemitJson\s*\(([^;]*);/g)) names.push(...[...args.matchAll(/"(\w+\.[\w.]+)"/g)].map((m) => m[1]));
  for (const name of names) sent.set(name, [...new Set([...(sent.get(name) ?? []), where])]);
}

/** The names the window listens to: on("x", ...) or on<...>("x", ...) in ui/src. */
const heard = new Set<string>();
for (const file of files(join(root, "ui/src"), /\.tsx?$/))
  for (const m of readFileSync(file, "utf8").matchAll(/(?<![\w.$])on(?:<[^>]*>)?\(\s*"([\w.]+)"/g)) heard.add(m[1]);

test("all three were read", () => {
  assert.ok(events.size > 15 && events.has("project.state") && events.has("ai.chat"), `Events read as ${[...events]}`);
  assert.ok(sent.has("transport.tick") && sent.has("project.patch"), "the engine's emit or emitJson calls weren't found");
  assert.ok(heard.has("transport.tick") && heard.has("project.patch"), "the window's on() calls weren't found");
});

test("every event the engine sends is in Events", () => {
  const unknown = [...sent].filter(([name]) => !events.has(name)).map(([name, where]) => `${name} (${where.join(", ")})`);
  assert.deepEqual(unknown, []);
});

test("every event in Events is one the engine sends", () => {
  assert.deepEqual([...events].filter((name) => !sent.has(name)), []);
});

test("the window listens to every event in Events", () => {
  assert.deepEqual([...events].filter((name) => !heard.has(name)), []);
});

test("the window listens only to events in Events", () => {
  assert.deepEqual([...heard].filter((name) => !events.has(name)), []);
});
