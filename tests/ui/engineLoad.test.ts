// The status bar's audio load (ui/src/transport/loadFigures.ts).
import assert from "node:assert/strict";
import { test } from "node:test";
import { readLoad, startCount } from "../../ui/src/transport/loadFigures.ts";

const figures = (cpu: number, slowBlocks = 0, driverDropouts: number | null = null) => ({ cpu, slowBlocks, driverDropouts });

test("the share is shown in whole percent, and as high from 80", () => {
  assert.deepEqual(readLoad(startCount(), figures(0.123)).view, { percent: 12, dropouts: 0, state: "ok" });
  assert.equal(readLoad(startCount(), figures(0.8)).view.state, "high");
  assert.equal(readLoad(startCount(), figures(1.7)).view.percent, 100);
});

test("gaps count from when playback started, the driver's and the engine's own together", () => {
  let { count, view } = readLoad(startCount(), figures(0.2, 5, 3)); // from before
  assert.equal(view.dropouts, 0);
  ({ count, view } = readLoad(count, figures(0.2, 7, 4)));
  assert.deepEqual(view, { percent: 20, dropouts: 3, state: "late" });
  assert.equal(readLoad(startCount(), figures(0.2, 7, 4)).view.dropouts, 0); // played again
});

test("the engine's count beginning again isn't taken for gaps", () => {
  const { count } = readLoad(startCount(), figures(0.2, 9));
  const after = readLoad(count, figures(0.2, 1));
  assert.equal(after.view.dropouts, 0);
  assert.equal(readLoad(after.count, figures(0.2, 2)).view.dropouts, 1);
});
