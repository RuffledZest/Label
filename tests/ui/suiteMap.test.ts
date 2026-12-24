// Every app test suite (tests/e2e/*-test.mjs) is started by tests/e2e/run-all.mjs and named in the
// map of tools/verify.mjs, so a new feature's suite can't be left out of a full run or of the
// suites verify picks for the files a change touches. Both files are read as text, as
// effects.test.ts reads ui/src. Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";

const repo = join(import.meta.dirname, "../..");
const e2e = join(repo, "tests/e2e");

// Suites that are knowingly left out, with the reason. A name here that no longer needs to be
// here fails the last test, so the lists only shrink.
const notInRunAll: Record<string, string> = {
  "reaper-test": "drives REAPER and runs on its own (verify.mjs skips it too)",
};
const notInVerifyMap: Record<string, string> = {
  "reaper-test": "drives REAPER and runs on its own",
  "asio-test": "needs an ASIO driver; run-all runs it, skipping without one",
  "ai-evals-test": "no map line yet: add one for the files it covers and drop it from this list",
  "vocal-live-test": "no map line yet: add one for the files it covers and drop it from this list",
};

const suiteFiles = (): string[] =>
  readdirSync(e2e).filter((f) => /-test\.mjs$/.test(f)).map((f) => f.replace(/\.mjs$/, "")).sort();

// The suite names run-all.mjs starts: every "<name>-test.mjs" string in it.
const runAllSuites = (text: string): Set<string> =>
  new Set([...text.matchAll(/"([\w-]+-test)\.mjs"/g)].map((m) => m[1]));

// The suite names in verify.mjs's map: every "<name>-test" string from `const aiSuites` (used by
// the map) to the end of `const map = [...]`.
function verifyMapSuites(text: string): Set<string> {
  const start = text.indexOf("const aiSuites");
  const mapStart = text.indexOf("const map = [", start);
  const end = text.indexOf("\n];", mapStart);
  assert.ok(start >= 0 && mapStart > start && end > mapStart,
    "tools/verify.mjs: couldn't find `const aiSuites` followed by `const map = [ ... ];`");
  return new Set([...text.slice(start, end).matchAll(/"([\w-]+-test)"/g)].map((m) => m[1]));
}

const missing = (suites: string[], have: Set<string>, allowed: Record<string, string>) =>
  suites.filter((s) => !have.has(s) && !(s in allowed));

const runAll = () => readFileSync(join(e2e, "run-all.mjs"), "utf8");
const verify = () => readFileSync(join(repo, "tools/verify.mjs"), "utf8");

test("run-all.mjs starts every suite", () => {
  const left = missing(suiteFiles(), runAllSuites(runAll()), notInRunAll);
  assert.deepEqual(left, [], "add these to the lists in tests/e2e/run-all.mjs:\n" + left.join("\n"));
});

test("verify.mjs maps every suite to the files it covers", () => {
  const left = missing(suiteFiles(), verifyMapSuites(verify()), notInVerifyMap);
  assert.deepEqual(left, [], "give these a line in the map in tools/verify.mjs:\n" + left.join("\n"));
});

test("run-all.mjs and verify.mjs name only suites that exist", () => {
  const files = new Set(suiteFiles());
  const gone = [...runAllSuites(runAll())].filter((s) => !files.has(s)).map((s) => `run-all.mjs: ${s}`)
    .concat([...verifyMapSuites(verify())].filter((s) => !files.has(s)).map((s) => `verify.mjs: ${s}`));
  assert.deepEqual(gone, [], "no tests/e2e file for:\n" + gone.join("\n"));
});

test("the lists of suites left out are still needed", () => {
  const files = new Set(suiteFiles());
  const run = runAllSuites(runAll());
  const mapped = verifyMapSuites(verify());
  const stale = Object.keys(notInRunAll).filter((s) => !files.has(s) || run.has(s)).map((s) => `notInRunAll: ${s}`)
    .concat(Object.keys(notInVerifyMap).filter((s) => !files.has(s) || mapped.has(s)).map((s) => `notInVerifyMap: ${s}`));
  assert.deepEqual(stale, [], "take these out of the lists in tests/ui/suiteMap.test.ts:\n" + stale.join("\n"));
});

test("the readers find suites in text shaped like the two files", () => {
  assert.deepEqual([...runAllSuites(`const shared = ["a-test.mjs", ["b-test.mjs", exe]];\nconst x = "c.mjs";`)],
    ["a-test", "b-test"]);
  const text = `const aiSuites = ["ai-x-test"];\nconst map = [\n  [/x/, ["one-test", "two-test"]],\n];\nconst smoke = ["late-test"];`;
  assert.deepEqual([...verifyMapSuites(text)].sort(), ["ai-x-test", "one-test", "two-test"]);
  assert.throws(() => verifyMapSuites("const smoke = [];"));
});
