// File → Remove Unused Audio… (ui/src/song/unusedAudio.ts): the menu asks, and the dialog that listens
// opens. Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import { onUnusedAudioRequest, requestUnusedAudio } from "../../ui/src/song/unusedAudio.ts";

test("asking with nobody listening does nothing", () => {
  assert.doesNotThrow(() => requestUnusedAudio());
});

test("each ask reaches every listener once, until it stops", () => {
  let first = 0, second = 0;
  const stopFirst = onUnusedAudioRequest(() => first++);
  const stopSecond = onUnusedAudioRequest(() => second++);
  requestUnusedAudio();
  requestUnusedAudio();
  assert.deepEqual([first, second], [2, 2]);
  stopFirst();
  requestUnusedAudio();
  assert.deepEqual([first, second], [2, 3]);
  stopSecond();
  requestUnusedAudio();
  assert.deepEqual([first, second], [2, 3]);
});

test("stopping twice is harmless, and listening again works", () => {
  let heard = 0;
  const handler = () => heard++;
  const stop = onUnusedAudioRequest(handler);
  stop();
  stop();
  const again = onUnusedAudioRequest(handler);
  requestUnusedAudio();
  assert.equal(heard, 1);
  again();
});

