// What the Export window starts with: the last export's options, where they still make sense.
import assert from "node:assert/strict";
import { test } from "node:test";
import { startOptions } from "../../ui/src/settings/exportOptions.ts";

const usual = { format: "wav", bitDepth: 24, mp3Kbps: 320, sampleRate: 48000, mono: false, tail: 3, target: "none" };

test("the first export starts with the usual options, at the device's rate", () => {
  assert.deepEqual(startOptions(null, null), usual);
  assert.deepEqual(startOptions(undefined, 44100), { ...usual, sampleRate: 44100 });
  assert.deepEqual(startOptions(null, 192000), usual); // a rate Label doesn't export at
});

test("the last export's options come back, over the device's rate", () => {
  const last = { format: "mp3", bitDepth: 16, mp3Kbps: 192, sampleRate: 44100, mono: true, tail: 0, target: "none" };
  assert.deepEqual(startOptions(last, 48000), last);
});

test("options that don't go together, or make no sense, are the usual ones", () => {
  assert.equal(startOptions({ format: "flac", bitDepth: 32 }, null).bitDepth, 24);
  assert.equal(startOptions({ format: "mp3", sampleRate: 96000 }, 96000).sampleRate, 48000);
  assert.deepEqual(startOptions({ format: "ogg", bitDepth: "24", mp3Kbps: 1, sampleRate: -1, mono: "yes", tail: 1e9, target: "loud" }, null), usual);
  assert.deepEqual(startOptions("damaged", null), usual);
});
