// The output's measured delay: the playhead it holds back (ui/src/state/heard.ts) and the calibration
// that measures it (ui/src/transport/soundDelay.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { heardAt, isWaiting, remember, type Moment } from "../../ui/src/state/heard.ts";
import { addClick, clampDelay, FLASH_MS, firstGuess, isLit, middle, shownDelay } from "../../ui/src/transport/soundDelay.ts";

const near = (a: number, b: number, by = 0.001) => assert.ok(Math.abs(a - b) <= by, `${a} is not ${b}`);

/** Ticks every 33 ms: `positionAt` says where the engine is, from time 0. */
function played(positionAt: (ms: number) => number, untilMs: number, delayMs: number): Moment[] {
  let past: Moment[] = [];
  for (let at = 0; at <= untilMs; at += 33) past = remember(past, { position: positionAt(at), at }, delayMs, at === 0);
  return past;
}

test("with no delay it is the last tick carried on, and nothing older is kept", () => {
  const past = played((ms) => ms / 1000, 990, 0);
  assert.equal(past.length, 1);
  near(heardAt(past, 0, 1000), 1);
  assert.equal(isWaiting(past, 0, 1000), false);
});

test("the playhead is behind by the delay once the sound has arrived", () => {
  const past = played((ms) => 5 + ms / 1000, 2013, 300);
  near(heardAt(past, 300, 2020), 5 + 1.72);
  assert.equal(isWaiting(past, 300, 2020), false);
});

test("it waits at the start until the first sound arrives, and never goes before it", () => {
  const past = played((ms) => 5 + ms / 1000, 198, 300);
  assert.equal(heardAt(past, 300, 200), 5);
  assert.equal(isWaiting(past, 300, 200), true);
  assert.equal(isWaiting(past, 300, 300), false);
});

test("a loop's end is heard before its start again", () => {
  // Loops from 4 s back to 2 s, 1 s after it began.
  const engine = (ms: number) => (ms < 1000 ? 3 + ms / 1000 : 2 + (ms - 1000) / 1000);
  near(heardAt(played(engine, 1155, 300), 300, 1160), 3.86); // the engine is past the jump, the ear isn't
  near(heardAt(played(engine, 1485, 300), 300, 1500), 2.2);
});

test("moving the playhead takes effect at once", () => {
  const past = remember(played((ms) => ms / 1000, 990, 300), { position: 40, at: 1000 }, 300, true);
  assert.equal(heardAt(past, 300, 1005), 40);
});

test("a long song keeps no more ticks than the delay needs", () => {
  assert.ok(played((ms) => ms / 1000, 60_000, 1000).length <= 33);
});

test("what the bottom bar shows: the measured delay, else the driver's, unsure on Bluetooth", () => {
  assert.equal(shownDelay({ outputLatencyMs: 20, measuredDelayMs: null, bluetooth: false }), "20 ms");
  assert.equal(shownDelay({ outputLatencyMs: 20, measuredDelayMs: null, bluetooth: true }), "20+ ms");
  assert.equal(shownDelay({ outputLatencyMs: 20, measuredDelayMs: 320, bluetooth: true }), "320 ms");
  assert.equal(shownDelay({ outputLatencyMs: 20, measuredDelayMs: 0, bluetooth: false }), "0 ms");
});

test("calibrating starts near the answer", () => {
  assert.equal(firstGuess({ outputLatencyMs: 20.4, measuredDelayMs: null, bluetooth: false }), 20);
  assert.equal(firstGuess({ outputLatencyMs: 20, measuredDelayMs: null, bluetooth: true }), 250);
  assert.equal(firstGuess({ outputLatencyMs: 20, measuredDelayMs: 410, bluetooth: true }), 410);
  assert.equal(clampDelay(-3), 0);
  assert.equal(clampDelay(5000), 1000);
});

test("the flash comes the delay after each click, however uneven the news of the clicks is", () => {
  const lateness = [4, 3, 41, 5, 4, 3, 60, 4];
  let starts: number[] = [];
  lateness.forEach((late, i) => (starts = addClick(starts, { number: i + 1, agoMs: 2, periodMs: 1200 }, 10_000 + (i + 1) * 1200 + 2 + late)));
  const start = middle(starts);
  near(start, 10_004, 1);
  const click = start + 20 * 1200;
  assert.equal(isLit(start, 1200, 320, click + 319), false);
  assert.equal(isLit(start, 1200, 320, click + 321), true);
  assert.equal(isLit(start, 1200, 320, click + 320 + FLASH_MS + 1), false);
  assert.equal(isLit(start, 1200, 0, click), true);
});
