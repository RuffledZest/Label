// A song's saved chat shown again in the panel (ui/src/assistant/transcript.ts): the same lines as
// a live request, Label's notes where the AI got a summary, and a request cut short never shown
// as still working.
import { test } from "node:test";
import assert from "node:assert/strict";
import { activityOf, entriesFrom, withNote } from "../../ui/src/assistant/transcript.ts";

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

test("one saved tool call: a look that worked is left out, a failed look and every change show", () => {
  assert.equal(activityOf({ name: "get_song", args: {}, ok: true }), null);
  assert.equal(activityOf({ name: "get_effect", ok: true }), null); // no args saved
  assert.deepEqual(activityOf({ name: "get_notes", args: {}, ok: false, error: "No such clip" }),
    { line: "Read a clip's notes", ok: false, error: "No such clip" });
  assert.deepEqual(activityOf({ name: "set_tempo", args: { bpm: 120 }, ok: true }),
    { line: "Set the tempo to 120 BPM", ok: true, error: undefined });
  assert.deepEqual(activityOf({ name: "set_tempo", args: { bpm: 999 }, ok: false, error: "Tempo out of range" }),
    { line: "Set the tempo to 999 BPM", ok: false, error: "Tempo out of range" });
});

test("one saved tool call: bars are counted in the song's meter", () => {
  const move = { name: "move_clip", args: { start_beat: 12 }, ok: true };
  assert.equal(activityOf(move)?.line, "Moved a clip to bar 4"); // 4/4 by default
  assert.equal(activityOf(move, 3)?.line, "Moved a clip to bar 5");
  assert.equal(activityOf({ name: "move_clip", ok: true })?.line, "Moved a clip"); // no args saved
});

test("a saved reply that ended in an error or a refusal isn't shown as stopped; an empty note is left out", () => {
  const entries = entriesFrom([
    { role: "note", text: "" },
    { role: "user", text: "make it jazz" },
    { role: "assistant", error: "The service is busy" },
    { role: "user", text: "do something else" },
    { role: "assistant", refused: true },
  ]);
  assert.deepEqual(entries.map((e) => e.kind), ["user", "assistant", "user", "assistant"]);
  const failed = entries[1];
  assert.equal(failed.kind, "assistant");
  if (failed.kind !== "assistant") return;
  assert.equal(failed.error, "The service is busy");
  assert.equal(failed.stopped, false);
  assert.equal(failed.text, "");
  const refused = entries[3];
  assert.equal(refused.kind, "assistant");
  if (refused.kind !== "assistant") return;
  assert.equal(refused.refused, true);
  assert.equal(refused.stopped, false);
});

test("a saved reply cut short after only reading the song shows as stopped", () => {
  const [, reply] = entriesFrom([
    { role: "user", text: "what key is it in?" },
    { role: "assistant", tools: [{ name: "get_song", ok: true }] },
  ]);
  assert.equal(reply.kind, "assistant");
  if (reply.kind !== "assistant") return;
  assert.equal(reply.stopped, true);
  assert.deepEqual(reply.activity, []);
});
