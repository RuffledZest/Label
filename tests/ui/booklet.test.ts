// The picture booklet (tools/booklet.mjs): what its text names has to exist, so a renamed command or a
// removed picture is noticed when it changes, not when the booklet is next made. That the callouts still
// point at something is checked by the script itself, in the running window. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { keyCommands } from "../../ui/src/keys/keymap.ts";
// @ts-expect-error plain JavaScript, without types
import { chapters } from "../../tools/booklet/chapters.mjs";
// @ts-expect-error plain JavaScript, without types
import { graphs } from "../../tools/booklet/graphs.mjs";
// @ts-expect-error plain JavaScript, without types
import { shots } from "../../tools/booklet/shots.mjs";

type Part = { kind: string; name?: string };
const parts = (chapters as { parts: Part[] }[]).flatMap((c) => c.parts);
const named = (kind: string) => parts.filter((p) => p.kind === kind).map((p) => p.name!);
const shotNames = (shots as { name: string }[]).map((s) => s.name);

test("every key the booklet names is a command's", () => {
  const ids = [...JSON.stringify([chapters, shots]).matchAll(/\{key:(\w+)\}/g)].map((m) => m[1]);
  assert.ok(ids.length > 20, `only ${ids.length} keys read`);
  const known = new Set<string>(keyCommands.map((c) => c.id));
  assert.deepEqual(ids.filter((id) => !known.has(id)), []);
});

test("every picture and graph it shows is there, and every one there is shown", () => {
  assert.deepEqual([...new Set(named("picture"))].sort(), [...shotNames].sort());
  assert.deepEqual([...new Set(named("graph"))].sort(), Object.keys(graphs).sort());
});

test("the graphs are drawn whole", () => {
  for (const [name, draw] of Object.entries(graphs as Record<string, () => string>)) assert.ok(!/NaN|undefined|Infinity/.test(draw()), name);
});
