// Whether the song has clips whose audio is missing (ui/src/missing/missingFiles.ts).
import assert from "node:assert/strict";
import { test } from "node:test";
import { missingAudio, onMissingFilesRequest, requestMissingFiles } from "../../ui/src/missing/missingFiles.ts";

const song = (clips: object[], plugins: object[] = []) => ({ tracks: [{ clips, plugins }] }) as unknown as Parameters<typeof missingAudio>[0];

test("audio clips and take folders with a missing file count; the others don't", () => {
  assert.equal(missingAudio(song([{ kind: "audio", missing: false }, { kind: "midi" }])), 0);
  assert.equal(missingAudio(song([{ kind: "audio", missing: true }, { kind: "takes", missing: true }, { kind: "audio", missing: false }])), 2);
});

test("drum pads and samplers whose file is missing count too", () => {
  assert.equal(missingAudio(song([], [{ pads: [{ missing: true }, { missing: false }] }, { sound: { missing: true } }, { sound: null }, {}])), 2);
});

test("the window can be asked for from anywhere, until whoever shows it is gone", () => {
  let asked = 0;
  const off = onMissingFilesRequest(() => asked++);
  requestMissingFiles();
  off();
  requestMissingFiles();
  assert.equal(asked, 1);
});
