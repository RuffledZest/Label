// What Settings → Editing shows for the sung phrases Label keeps (ui/src/settings/keptSize.ts).
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import { GB, keptMegabytes } from "../../ui/src/settings/keptSize.ts";

const read = (path: string) => readFileSync(new URL(`../../${path}`, import.meta.url), "utf8");

test("a full folder reads as 1024 MB, never more than the 1 GB the note names", () => {
  assert.equal(keptMegabytes(1024 ** 3), 1024); // 1074 when counted in millions of bytes
  assert.equal(keptMegabytes(1024 ** 3 + 5e6), 1024); // briefly over the limit while the oldest go
  assert.equal(keptMegabytes(50 * 1024 ** 3), 1024);
  assert.equal(keptMegabytes(1024 ** 3 - 1), 1024);
});

test("sizes round up to whole megabytes, and nothing kept is 0", () => {
  assert.equal(keptMegabytes(0), 0);
  assert.equal(keptMegabytes(1), 1);
  assert.equal(keptMegabytes(1024 * 1024), 1);
  assert.equal(keptMegabytes(1024 * 1024 + 1), 2);
  assert.equal(keptMegabytes(300 * 1024 * 1024), 300);
  for (const odd of [-1, Number.NaN]) assert.equal(keptMegabytes(odd), 0);
});

test("a smaller limit caps the size at that limit", () => {
  assert.equal(keptMegabytes(GB, 256 * 1024 * 1024), 256);
});

test("the limit here is the engine's for sung phrases, and the note shows the size through it", () => {
  const engine = read("engine/daw/SungPhrases.h").match(/usualLimit\s*=\s*([\dL\s*]+);/);
  assert.ok(engine, "SungPhrases.h no longer says usualLimit = …");
  const bytes = engine[1].split("*").map((n) => Number(n.replace(/LL/g, "").trim())).reduce((a, b) => a * b, 1);
  assert.equal(bytes, GB, "the engine's limit changed: change keptSize.ts and the note's \"1 GB\" with it");
  const settings = read("ui/src/settings/EditingSettings.tsx");
  assert.match(settings, /Uses \{size\} MB of up to 1 GB/);
  assert.match(settings, /size:\s*keptMegabytes\(settings\.sungBytes\)/);
});
