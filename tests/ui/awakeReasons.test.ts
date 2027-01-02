// Why a heavy track plays live instead of resting, as the audio load panel says it
// (ui/src/transport/awake.ts): every reason the engine can send (Session::whyAwake and
// Session::inUse in engine/daw/Session.cpp, read as text) is an AwakeReason in
// ui/src/bridge/protocol.ts and back, and each has words of its own, in English and Japanese.
// Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { afterEach, test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import type { AwakeReason } from "../../ui/src/bridge/protocol.ts";
import { awakeWords } from "../../ui/src/transport/awake.ts";
import { setLanguage } from "../../ui/src/i18n/i18n.ts";

const repo = join(import.meta.dirname, "../..");
/** A file as text, with the line ends of every system read alike (a Windows checkout has CRLF). */
const read = (path: string) => readFileSync(join(repo, path), "utf8").replace(/\r\n/g, "\n");

/** The string literals a C++ function of Session returns (its body up to the next function). */
function returned(source: string, name: string): string[] {
  const start = source.indexOf(`juce::String Session::${name} (`);
  assert.ok(start >= 0, `Session::${name} not found`);
  const body = source.slice(start, source.indexOf("\n}\n", start));
  return [...body.matchAll(/return "(\w+)";/g)].map((m) => m[1]);
}

const session = read("engine/daw/Session.cpp");
const sent = new Set([...returned(session, "whyAwake"), ...returned(session, "inUse")]);
// `whyAwake` also ends on a choice between two: `isPlaying() ? "playing" : "soon"`.
const lastLine = /isPlaying\(\) \? "(\w+)" : "(\w+)";\n\}/.exec(session.slice(session.indexOf("juce::String Session::whyAwake (")));
if (lastLine) sent.add(lastLine[1]).add(lastLine[2]);

const protocol = read("ui/src/bridge/protocol.ts");
const union = /export type AwakeReason = ([^;]+);/.exec(protocol);
const reasons = union ? [...union[1].matchAll(/"(\w+)"/g)].map((m) => m[1] as AwakeReason) : [];

afterEach(() => setLanguage("en"));

test("both lists are read", () => {
  assert.ok(lastLine, "whyAwake's last line, playing or soon, was read");
  assert.ok(sent.size >= 10, [...sent].join(", "));
  assert.ok(reasons.length >= 10, reasons.join(", "));
});

test("every reason the engine sends is an AwakeReason, and every AwakeReason is sent", () => {
  for (const why of sent) assert.ok(reasons.includes(why as AwakeReason), `the engine sends "${why}", which AwakeReason lacks`);
  for (const why of reasons) assert.ok(sent.has(why), `AwakeReason has "${why}", which the engine never sends`);
});

test("each reason has words of its own", () => {
  const words = reasons.map((why) => awakeWords(why));
  for (const [i, w] of words.entries()) assert.ok(typeof w === "string" && w.length > 0, `"${reasons[i]}" has no words`);
  assert.equal(new Set(words).size, words.length, "two reasons read the same");
  // The panel writes "{track}: {reason}." itself.
  for (const w of words) assert.ok(!w.endsWith("."), `"${w}" ends with a full stop`);
});

test("each reason is said in Japanese", () => {
  const english = reasons.map((why) => awakeWords(why));
  setLanguage("ja");
  for (const [i, why] of reasons.entries()) {
    const ja = awakeWords(why);
    assert.notEqual(ja, english[i], `"${why}" has no Japanese`);
    assert.ok(/[\u3040-\u30ff\u4e00-\u9fff]/.test(ja), `"${why}": ${ja}`);
  }
});
