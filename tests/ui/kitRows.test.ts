import assert from "node:assert/strict";
import { test } from "node:test";
import { kitRows, kitShift } from "../../ui/src/pianoroll/kitRows.ts";

const pads = Array.from({ length: 16 }, (_, i) => ({ note: 36 + i }));

test("a kit's clip shows its drums' rows, and any other row that has a note already", () => {
  assert.deepEqual(kitRows(pads, []), [36, 51]);
  assert.deepEqual(kitRows(pads, [{ pitch: 40 }]), [36, 51]);
  assert.deepEqual(kitRows(pads, [{ pitch: 54 }, { pitch: 30 }]), [30, 54]);
});

test("hits move together and stop at the last drum", () => {
  assert.equal(kitShift(pads, [36, 40], 3), 3);
  assert.equal(kitShift(pads, [36, 40], -5), 0);
  assert.equal(kitShift(pads, [40, 50], 12), 1);
});

test("a note without a drum can be moved to one", () => {
  assert.equal(kitShift(pads, [54], -6), -6);
  assert.equal(kitShift(pads, [54], 3), 3);
  assert.equal(kitShift(pads, [54, 38], -6), -2);
});
