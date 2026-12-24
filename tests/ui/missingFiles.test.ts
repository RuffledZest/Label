// Whether the song has clips whose audio is missing (ui/src/missing/missingFiles.ts).
import assert from "node:assert/strict";
import { test } from "node:test";
import { clipsMissingAudio, onMissingFilesRequest, requestMissingFiles } from "../../ui/src/missing/missingFiles.ts";

const song = (...clips: object[]) => ({ tracks: [{ clips }] }) as unknown as Parameters<typeof clipsMissingAudio>[0];

test("audio clips and take folders with a missing file count; the others don't", () => {
  assert.equal(clipsMissingAudio(song({ kind: "audio", missing: false }, { kind: "midi" })), 0);
  assert.equal(clipsMissingAudio(song({ kind: "audio", missing: true }, { kind: "takes", missing: true }, { kind: "audio", missing: false })), 2);
});

test("the window can be asked for from anywhere, until whoever shows it is gone", () => {
  let asked = 0;
  const off = onMissingFilesRequest(() => asked++);
  requestMissingFiles();
  off();
  requestMissingFiles();
  assert.equal(asked, 1);
});
