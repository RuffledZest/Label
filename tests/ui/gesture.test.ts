// A control that sends "start" is held until it sends "end": automation in Touch writes its value all that
// time. A double-click that sets the normal value sent only "start". Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { atOnce } from "../../ui/src/components/gesture.ts";

const root = join(import.meta.dirname, "../../ui/src");
const files = (dir: string): string[] =>
  readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
    e.isDirectory() ? files(join(dir, e.name)) : e.name.endsWith(".tsx") ? [join(dir, e.name)] : []);

test("a change made at once begins and ends", () => {
  const sent: string[] = [];
  atOnce((g) => sent.push(g));
  assert.deepEqual(sent, ["start", "end"]);
});

test("no click or double-click begins a gesture without ending it", () => {
  const bad: string[] = [];
  for (const file of files(root))
    readFileSync(file, "utf8").split(/\r?\n/).forEach((line, i) => {
      if (/on(Double)?Click=\{\(.*"start"/.test(line) && !line.includes('"end"')) bad.push(`${file.slice(root.length + 1)}:${i + 1}: ${line.trim()}`);
    });
  assert.deepEqual(bad, [], "send these through atOnce (components/gesture.ts):\n" + bad.join("\n"));
});
