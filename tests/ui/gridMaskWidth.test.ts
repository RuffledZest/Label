// The lanes' bar and beat lines when the lanes end before the song's last tempo starts
// (ui/src/arrange/time.ts gridMask). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { gridMask, type Grid } from "../../ui/src/arrange/time.ts";

// 120 bpm for 4 s, 60 bpm for 4 s, then 240: at 10 px a second, pieces start at 0, 40 and 80 px.
const changes: Grid = {
  bpm: 120,
  timeSignature: [4, 4],
  tempos: [
    { beat: 0, bpm: 120, time: 0 },
    { beat: 8, bpm: 60, time: 4 },
    { beat: 12, bpm: 240, time: 8 },
  ],
};

const layers = (m: { image: string }) => m.image.split("repeating-linear-gradient").length - 1;

test("the last tempo gets no layers when the lanes end before it starts", () => {
  const m = gridMask(changes, 10, 50);
  assert.equal(layers(m), 4);
  assert.equal(m.position, "0px 0, 0px 0, 40px 0, 40px 0");
  assert.equal(m.size, "40px 100%, 40px 100%, 40px 100%, 40px 100%");
});

test("nor when the lanes end exactly where it starts", () => {
  assert.equal(layers(gridMask(changes, 10, 80)), 4);
  assert.equal(layers(gridMask(changes, 10, 81)), 6);
  assert.equal(gridMask(changes, 10, 81).size.split(", ").slice(-1)[0], "1px 100%");
});
