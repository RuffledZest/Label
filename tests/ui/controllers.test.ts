// Controller lanes (ui/src/pianoroll/controllers.ts; arranging step 6b). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { clampValue, erase, heldAt, laneInfo, paint, toEvents, toFlat, type ControllerEvent } from "../../ui/src/pianoroll/controllers.ts";

const mod = laneInfo("cc1")!;
const sustain = laneInfo("cc64")!;
const bend = laneInfo("pitchBend")!;

test("lane keys: the main lanes, any CC 0-127 by number, nothing else", () => {
  assert.equal(mod.name, "Mod wheel");
  assert.equal(laneInfo("cc74")!.name, "CC 74 Brightness");
  assert.equal(laneInfo("cc20")!.name, "CC 20");
  assert.equal(laneInfo("cc0")!.max, 127);
  assert.equal(bend.min, -8192);
  for (const bad of ["cc128", "cc", "cc01", "pitchbend", "velocity", "cc-1"]) assert.equal(laneInfo(bad), null, bad);
  assert.equal(laneInfo("cc7")!.rest, 100);
});

test("values hold until the next event; before the first there is none", () => {
  const events = toEvents([2, 64, 0, 10]); // sorted on the way in
  assert.deepEqual(events, [[0, 10], [2, 64]]);
  assert.deepEqual(toFlat(events), [0, 10, 2, 64]);
  assert.equal(heldAt(events, 1.9), 10);
  assert.equal(heldAt(events, 2), 64);
  assert.equal(heldAt([[1, 5]], 0.5), null);
});

test("values are whole and in range; toggles are on or off", () => {
  assert.equal(clampValue(mod, 130.4), 127);
  assert.equal(clampValue(mod, 63.6), 64);
  assert.equal(clampValue(sustain, 70), 127);
  assert.equal(clampValue(sustain, 40), 0);
  assert.equal(clampValue(bend, -9000), -8192);
});

test("a stroke becomes one event per grid line, repeats dropped, and what was there comes back after it", () => {
  const before: ControllerEvent[] = [[0, 20], [8, 90]];
  // A ramp from 0 to 100 over beats 1 to 2, on a half-beat grid.
  const after = paint(before, [[1, 0], [2, 100]], 0.5, mod);
  assert.deepEqual(after, [[0, 20], [1, 0], [1.5, 50], [2, 100], [2.5, 20], [8, 90]]);

  // Events inside the stretch are replaced; a flat stroke at the held value adds nothing there,
  // and after it the lane is as it was (the 70 that was in effect at beat 2 comes back there).
  assert.deepEqual(paint([[0, 20], [1.5, 70], [8, 90]], [[1, 20], [1.9, 20]], 0.5, mod), [[0, 20], [2, 70], [8, 90]]);
  assert.deepEqual(paint([[0, 20], [8, 90]], [[1, 20], [1.9, 20]], 0.5, mod), [[0, 20], [8, 90]]);

  // On an empty lane, the stroke's end returns to the lane's resting value (pitch bend: centre).
  assert.deepEqual(paint([], [[0, 4096], [0.9, 4096]], 0.5, bend), [[0, 4096], [1, 0]]);
  // ...unless the next event is right there anyway.
  assert.deepEqual(paint([[1, 300]], [[0, 4096], [0.9, 4096]], 0.5, bend), [[0, 4096], [1, 300]]);

  // Sustain: drawn high is on (127), low is off.
  assert.deepEqual(paint([], [[0, 100], [1.9, 100]], 1, sustain), [[0, 127], [2, 0]]);
});

test("erase removes the events between two beats, ends included", () => {
  const events: ControllerEvent[] = [[0, 1], [1, 2], [2, 3], [3, 4]];
  assert.deepEqual(erase(events, 2, 1), [[0, 1], [3, 4]]);
  assert.deepEqual(erase(events, 5, 6), events);
});

test("each lane shows its values in its own words", () => {
  assert.equal(mod.format(63.6), "64");
  assert.equal(sustain.format(127), "On");
  assert.equal(sustain.format(64), "On");
  assert.equal(sustain.format(63), "Off");
  assert.equal(bend.format(0), "Centre");
  assert.equal(bend.format(0.4), "Centre");
  assert.equal(bend.format(4096), "+50%");
  assert.equal(bend.format(-8192), "-100%");
  assert.equal(laneInfo("cc65")!.format(0), "Off"); // a toggle from the More menu
  assert.equal(laneInfo("cc7")!.format(100), "100");
});

test("an empty stroke or no grid changes nothing", () => {
  const events: ControllerEvent[] = [[0, 20], [8, 90]];
  assert.equal(paint(events, [], 0.5, mod), events);
  assert.equal(paint(events, [[1, 50], [2, 60]], 0, mod), events);
});
