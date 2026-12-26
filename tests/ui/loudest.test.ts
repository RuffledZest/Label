// Which track Label names when it turned the sound off for being dangerously loud (state/loudest.ts).
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";

const { loudestTrack, suspectDb } = await import("../../ui/src/state/loudest.ts");

const track = (id: string, kind = "audio") => ({ id, name: `Track ${id}`, kind }) as Parameters<typeof loudestTrack>[0][number];

test("the loudest track is named, by its louder side", () => {
  assert.equal(loudestTrack([track("a"), track("b"), track("c")], { a: [14, 14], b: [-60, 30], c: [20, 20] }), "Track b");
});

test("folders and buses aren't: they pass on what tracks play", () => {
  assert.equal(loudestTrack([track("f", "folder"), track("b", "bus"), track("a")], { f: [40, 40], b: [41, 41], a: [26, 26] }), "Track a");
});

test("no track is blamed when none is that loud itself (an effect on the master)", () => {
  assert.equal(loudestTrack([track("a"), track("b")], { a: [suspectDb - 1, 0] }), null);
  assert.equal(loudestTrack([], {}), null);
});
