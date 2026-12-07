// A song's saved chat shown again in the panel (ui/src/assistant/transcript.ts): the same lines as
// a live request, Label's notes where the AI got a summary, and a request cut short never shown
// as still working.
import { test } from "node:test";
import assert from "node:assert/strict";
import { entriesFrom, withNote } from "../../ui/src/assistant/transcript.ts";

test("a saved chat comes back as the panel showed it", () => {
  const entries = entriesFrom([
    { role: "user", text: "make a bass line" },
    { role: "assistant", text: "Added a bass.", tools: [
      { name: "get_song", args: {}, ok: true },
      { name: "set_tempo", args: { bpm: 90 }, ok: true },
      { name: "get_notes", args: {}, ok: false, error: "No such clip" },
    ] },
    { role: "note", text: "The chat had grown long…" },
    { role: "user", text: "louder" },
    { role: "assistant", text: "", tools: [] },
  ]);
  assert.equal(entries.length, 5);
  assert.deepEqual(entries[0], { kind: "user", text: "make a bass line" });
  const reply = entries[1];
  assert.equal(reply.kind, "assistant");
  if (reply.kind !== "assistant") return;
  assert.equal(reply.done, true);
  assert.deepEqual(reply.activity.map((a) => a.line), ["Set the tempo to 90 BPM", "Read a clip's notes"]); // failed looks show
  assert.equal(reply.activity[1].ok, false);
  assert.deepEqual(entries[2], { kind: "note", text: "The chat had grown long…" });
  const cut = entries[4];
  assert.ok(cut.kind === "assistant" && cut.done && cut.stopped);
});

test("Label's note goes before the request it belongs to", () => {
  const list = entriesFrom([
    { role: "user", text: "one" }, { role: "assistant", text: "ok" },
    { role: "user", text: "two" }, { role: "assistant", text: "" },
  ]);
  const noted = withNote(list, "summary");
  assert.deepEqual(noted.map((e) => e.kind), ["user", "assistant", "note", "user", "assistant"]);
  assert.deepEqual(withNote([], "x").map((e) => e.kind), ["note"]);
});
