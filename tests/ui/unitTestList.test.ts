// A C++ test file that isn't in tests/CMakeLists.txt compiles nowhere and fails nothing: its tests
// just never run (UiSizeTests.cpp, 23 Dec 2026). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";

test("every C++ test file is in the test build", () => {
  const tests = join(import.meta.dirname, "..");
  const list = readFileSync(join(tests, "CMakeLists.txt"), "utf8");
  const listed = new Set([...list.matchAll(/^\s*unit\/(\w+\.cpp)/gm)].map((m) => m[1]));
  const missing = readdirSync(join(tests, "unit")).filter((f) => f.endsWith(".cpp") && !listed.has(f));
  assert.deepEqual(missing, [], "add these to target_sources in tests/CMakeLists.txt");
});
