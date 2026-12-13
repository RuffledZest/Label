// React calls whatever an effect returns as its cleanup. An effect written `useEffect(() => expr)`
// returns expr's value: el.scrollIntoView() returns a Promise in the app's WebView, and React
// calling it crashed the whole window (the undo history panel, 13 Dec 2026). A concise effect may
// only set state (returns nothing), subscribe (on…(): returns the unsubscribe function) or return
// a cleanup function (() => () => …); anything else goes in braces. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";

const root = join(import.meta.dirname, "../../ui/src");
const files = (dir: string): string[] =>
  readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
    e.isDirectory() ? files(join(dir, e.name)) : /\.(ts|tsx)$/.test(e.name) ? [join(dir, e.name)] : []);

test("concise effects only set state or subscribe", () => {
  const bad: string[] = [];
  for (const file of files(root))
    // \r?\n: on Windows the files have CRLF line ends, and `.` stops at the \r.
    readFileSync(file, "utf8").split(/\r?\n/).forEach((line, i) => {
      const m = line.match(/useEffect\(\s*\(\)\s*=>\s*(?!\{)(\S.*)$/);
      // Allowed: setting state, subscribing (on…() returns the unsubscribe), or returning a cleanup function.
      if (m && !/^(set[A-Z]\w*\(|on[A-Z]?\w*\(|\(\)\s*=>)/.test(m[1])) bad.push(`${file.slice(root.length + 1)}:${i + 1}: ${line.trim()}`);
    });
  assert.deepEqual(bad, [], "put these effects' bodies in braces:\n" + bad.join("\n"));
});
