// A song's saved chat at its edges (ui/src/assistant/transcript.ts): entries this version doesn't
// know, empty notes, and replies that ended in an error or a refusal. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { entriesFrom } from "../../ui/src/assistant/transcript.ts";
import type { AiSavedEntry } from "../../ui/src/bridge/protocol.ts";

test("an entry of a kind this version doesn't know is left out, and so is an empty note", () => {
  const saved = [
    { role: "user", text: "make it swing" },
    { role: "summary", text: "from a later Label" },
    { role: "note", text: "" },
    { role: "assistant", text: "Done." },
  ] as unknown as AiSavedEntry[];
  assert.deepEqual(entriesFrom(saved).map((e) => e.kind), ["user", "assistant"]);
});

test("a reply saved with nothing in it shows as stopped, with empty text", () => {
  const [reply] = entriesFrom([{ role: "assistant" }]);
  assert.deepEqual(reply, { kind: "assistant", text: "", activity: [], done: true, error: undefined, stopped: true, refused: undefined });
});

test("a reply that ended in an error or a refusal shows that, not as stopped", () => {
  const [failed, refused] = entriesFrom([
    { role: "assistant", error: "The AI service is busy" },
    { role: "assistant", refused: true },
  ]);
  assert.ok(failed.kind === "assistant" && refused.kind === "assistant");
  assert.equal(failed.error, "The AI service is busy");
  assert.equal(failed.stopped, false);
  assert.equal(refused.refused, true);
  assert.equal(refused.stopped, false);
});

test("a reply stopped by the user keeps its text and stays stopped", () => {
  const [reply] = entriesFrom([{ role: "assistant", text: "Half an answer", stopped: true }]);
  assert.ok(reply.kind === "assistant");
  assert.equal(reply.text, "Half an answer");
  assert.equal(reply.stopped, true);
});
