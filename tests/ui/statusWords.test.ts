// What the status bar says while something is going on (ui/src/transport/statusWords.ts). Run: node --test tests/ui
import "./hooks/ts-resolve.ts";
import assert from "node:assert/strict";
import test from "node:test";

const { statusHint } = await import("../../ui/src/transport/statusWords.ts");
const range = { start: 0, end: 4 };
const song = { recording: false, loop: false, punch: false, range: null };

test("nothing going on: nothing to say", () => {
  assert.equal(statusHint(song, false), null);
  assert.match(statusHint(song, true)!, /^Keep tapping/);
});

test("recording says when it ends, and how to get takes when looping without a range", () => {
  assert.equal(statusHint({ ...song, recording: true }, false), "Recording past the End until you press Space");
  assert.match(statusHint({ ...song, recording: true, loop: true }, false)!, /drag a range/);
  assert.match(statusHint({ ...song, recording: true, loop: true, range }, false)!, /a take each time round/);
  assert.match(statusHint({ ...song, recording: true, punch: true, range }, false)!, /only inside the range/);
  assert.match(statusHint({ ...song, recording: true, loop: true, punch: true, range }, true)!, /a take each time round/); // looping wins, as in the engine
});
