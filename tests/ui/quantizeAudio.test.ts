// Quantize Audio… (ui/src/arrange/quantizeAudio.ts): the grids the dialog offers, which clips it is for,
// and how a clip's menu asks for it. The grids' steps go to the engine's clip.quantize, which turns away a
// step outside what it accepts, so the engine's limits are read from Session.cpp as text, as
// commands.test.ts reads it. Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import type { ProjectState } from "../../ui/src/bridge/protocol.ts";
import { AUDIO_GRIDS, askToQuantize, audioClips, quantizeAsked } from "../../ui/src/arrange/quantizeAudio.ts";

const repo = join(import.meta.dirname, "../..");

test("each grid's step is its note value in quarter notes, a triplet two thirds of it", () => {
  for (const grid of AUDIO_GRIDS) {
    const [, denominator] = grid.name.match(/^1\/(\d+)$/)!.map(Number);
    const straight = 4 / denominator;
    assert.ok(Math.abs(grid.step - (grid.triplet ? (straight * 2) / 3 : straight)) < 1e-12, `${grid.name}${grid.triplet ? " triplet" : ""}: ${grid.step}`);
  }
});

test("the grids go from coarse to fine, with no two the same", () => {
  const steps = AUDIO_GRIDS.map((g) => g.step);
  for (let i = 1; i < steps.length; i++) assert.ok(steps[i] < steps[i - 1], `${steps[i]} after ${steps[i - 1]}`);
  assert.deepEqual(AUDIO_GRIDS.map((g) => g.name + (g.triplet ? "T" : "")), ["1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"]);
});

test("every grid's step is one the engine accepts", () => {
  const session = readFileSync(join(repo, "engine/daw/Session.cpp"), "utf8");
  const body = session.slice(session.indexOf("void Session::quantizeAudio"));
  const limits = body.match(/step < ([\d.]+) \/ ([\d.]+) \|\| step > ([\d.]+)/);
  assert.ok(limits, "the engine's check of the step wasn't found in Session::quantizeAudio");
  const [smallest, largest] = [Number(limits[1]) / Number(limits[2]), Number(limits[3])];
  for (const grid of AUDIO_GRIDS) assert.ok(grid.step >= smallest && grid.step <= largest, `${grid.name}${grid.triplet ? " triplet" : ""}: ${grid.step} is outside ${smallest} to ${largest}`);
});

const song = {
  tracks: [
    { clips: [{ id: "a1", kind: "audio" }, { id: "m1", kind: "midi" }] },
    { clips: [] },
    { clips: [{ id: "a2", kind: "audio" }, { id: "t1", kind: "takes" }] },
  ],
} as unknown as Pick<ProjectState, "tracks">;

// A take folder ("takes") is left out too: the engine asks for it to be flattened first.
test("it is for the asked clips that are audio and still in the song", () => {
  assert.deepEqual(audioClips(song, ["a2", "a1"]).map((c) => c.id), ["a1", "a2"]); // in the song's order
  assert.deepEqual(audioClips(song, ["m1", "t1"]), []);
  assert.deepEqual(audioClips(song, ["a1", "gone"]).map((c) => c.id), ["a1"]);
  assert.deepEqual(audioClips(song, []), []);
});

test("a clip's menu asks, the dialog hears, and closing asks for nothing", () => {
  let heard = 0;
  const stop = quantizeAsked.subscribe(() => heard++);
  askToQuantize(["a1", "a2"]);
  assert.deepEqual([heard, quantizeAsked.current()], [1, ["a1", "a2"]]);
  askToQuantize([]);
  assert.deepEqual([heard, quantizeAsked.current()], [2, []]);
  stop();
  askToQuantize(["a1"]);
  assert.equal(heard, 2, "heard after it stopped listening");
  assert.deepEqual(quantizeAsked.current(), ["a1"]);
  askToQuantize([]);
});

test("the same answer until asked again, as useSyncExternalStore needs", () => {
  askToQuantize(["a1"]);
  assert.equal(quantizeAsked.current(), quantizeAsked.current());
  askToQuantize([]);
});
