// Where an effect dragged in the mixer lands (ui/src/mixer/insertDrop.ts).
import { test } from "node:test";
import assert from "node:assert/strict";
import { insertDropTarget, type StripBox } from "../../ui/src/mixer/insertDrop.ts";

// Two strips side by side: an instrument track (synth, EQ, Reverb) and a bus (Delay).
const slot = (id: string, row: number, instrument = false) => ({ id, top: 100 + row * 24, bottom: 122 + row * 24, instrument });
const strips: StripBox[] = [
  { target: "keys", left: 0, right: 100, top: 100, bottom: 200, slots: [slot("synth", 0, true), slot("eq", 1), slot("verb", 2)] },
  { target: "bus", left: 100, right: 200, top: 100, bottom: 200, slots: [slot("delay", 0)] },
];

test("dropping above a slot's middle puts it before that slot", () => {
  // Reverb dragged over the top half of EQ: before EQ, i.e. index 1 counted without Reverb.
  const d = insertDropTarget(strips, 50, 126, "verb", "keys");
  assert.deepEqual({ target: d?.target, index: d?.index, unchanged: d?.unchanged }, { target: "keys", index: 1, unchanged: false });
  assert.equal(d?.lineY, 124); // the top of EQ
});

test("nothing goes above the instrument", () => {
  const d = insertDropTarget(strips, 50, 95, "verb", "keys");
  assert.equal(d?.index, 1);
});

test("below the last slot is the end; the same place is unchanged", () => {
  const d = insertDropTarget(strips, 50, 190, "verb", "keys");
  assert.deepEqual({ index: d?.index, unchanged: d?.unchanged }, { index: 2, unchanged: true });
  // EQ dragged to the end moves it after Reverb.
  const eq = insertDropTarget(strips, 50, 190, "eq", "keys");
  assert.deepEqual({ index: eq?.index, unchanged: eq?.unchanged }, { index: 2, unchanged: false });
});

test("onto another strip, and nowhere outside the inserts", () => {
  const d = insertDropTarget(strips, 150, 105, "eq", "keys");
  assert.deepEqual({ target: d?.target, index: d?.index, unchanged: d?.unchanged }, { target: "bus", index: 0, unchanged: false });
  assert.equal(insertDropTarget(strips, 150, 300, "eq", "keys"), null);
  assert.equal(insertDropTarget(strips, 250, 120, "eq", "keys"), null);
});

test("an empty strip takes it at its top", () => {
  const empty: StripBox[] = [{ target: "vox", left: 0, right: 100, top: 300, bottom: 320, slots: [] }];
  const d = insertDropTarget(empty, 50, 310, "eq", "keys");
  assert.deepEqual({ target: d?.target, index: d?.index, lineY: d?.lineY }, { target: "vox", index: 0, lineY: 300 });
});
