// The song after a project.patch (ui/src/state/projectPatch.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { applyPatch, isNewer } from "../../ui/src/state/projectPatch.ts";
import type { ProjectPatch, ProjectState, TrackState } from "../../ui/src/bridge/protocol.ts";

const track = (id: string, name: string) => ({ id, name }) as unknown as TrackState;
const song = (seq: number, tracks: TrackState[], fields: Partial<ProjectState> = {}) =>
  ({ name: "Song", dirty: false, bpm: 120, seq, tracks, ...fields }) as unknown as ProjectState;
const patch = (base: number, changed: TrackState[], fields: Partial<ProjectState> = {}) =>
  ({ name: "Song", dirty: true, bpm: 120, seq: base + 1, base, changed, ...fields }) as unknown as ProjectPatch;

test("a patch replaces the tracks it names and keeps the others as they were", () => {
  const a = track("1", "Kick"), b = track("2", "Snare"), c = track("3", "Bass");
  const next = applyPatch(song(4, [a, b, c]), patch(4, [track("2", "Snare 2")]));
  assert.ok(next);
  assert.deepEqual(next.tracks.map((t) => t.name), ["Kick", "Snare 2", "Bass"]);
  assert.equal(next.tracks[0], a); // the same objects: what draws them can skip them
  assert.equal(next.tracks[2], c);
});

test("a patch brings every field of the song, and its number", () => {
  const next = applyPatch(song(4, [track("1", "Kick")]), patch(4, [], { bpm: 98, name: "Renamed song" }));
  assert.ok(next);
  assert.equal(next.bpm, 98);
  assert.equal(next.name, "Renamed song");
  assert.equal(next.dirty, true);
  assert.equal(next.seq, 5);
  assert.equal("changed" in next, false);
  assert.equal("base" in next, false);
});

test("a patch that doesn't follow what is shown isn't applied (a send was missed)", () => {
  assert.equal(applyPatch(song(3, [track("1", "Kick")]), patch(4, [])), null);
  assert.equal(applyPatch(null, patch(4, [])), null);
  // A song shown from before patches were numbered.
  assert.equal(applyPatch({ ...song(0, []), seq: undefined }, patch(4, [])), null);
});

test("a patch naming a track that isn't shown isn't applied", () => {
  assert.equal(applyPatch(song(4, [track("1", "Kick")]), patch(4, [track("9", "New")])), null);
});

test("a whole song from a reply replaces what is shown unless a later send is shown", () => {
  assert.equal(isNewer(song(5, []), null), true);
  assert.equal(isNewer(song(5, []), song(5, [])), true);
  assert.equal(isNewer(song(6, []), song(5, [])), true);
  assert.equal(isNewer(song(4, []), song(5, [])), false);
});
