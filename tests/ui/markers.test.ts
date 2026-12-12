// Song markers (ui/src/arrange/markers.ts; arranging step 3): jumping with , and . and the colour
// list, which must match the engine's (engine/daw/Markers.cpp). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { MARKER_COLOURS, markerFrom, sectionMoves } from "../../ui/src/arrange/markers.ts";
import type { Marker } from "../../ui/src/bridge/protocol.ts";

const at = (id: string, time: number): Marker => ({ id, beat: time * 2, time, name: id, colour: "" });
const list = [at("intro", 0), at("verse", 8), at("chorus", 16)];

test("the next marker is the first one after the playhead", () => {
  assert.equal(markerFrom(list, 0, 1)?.id, "verse");
  assert.equal(markerFrom(list, 3, 1)?.id, "verse");
  // Sitting on a marker (as after a jump), the next one is the one after it.
  assert.equal(markerFrom(list, 8, 1)?.id, "chorus");
  assert.equal(markerFrom(list, 8.001, 1)?.id, "chorus");
  assert.equal(markerFrom(list, 16, 1), undefined);
  assert.equal(markerFrom([], 0, 1), undefined);
});

test("the previous marker is the last one before the playhead", () => {
  assert.equal(markerFrom(list, 20, -1)?.id, "chorus");
  assert.equal(markerFrom(list, 16, -1)?.id, "verse");
  assert.equal(markerFrom(list, 15.999, -1)?.id, "verse");
  assert.equal(markerFrom(list, 9, -1)?.id, "verse");
  assert.equal(markerFrom(list, 0, -1), undefined);
});

test("the UI offers exactly the engine's marker colours, the default first", () => {
  const here = path.dirname(fileURLToPath(import.meta.url));
  const engine = fs.readFileSync(path.join(here, "../../engine/daw/Markers.cpp"), "utf8");
  const listed = engine.match(/StringArray list \{([^}]*)\}/);
  assert.ok(listed, "engine/daw/Markers.cpp's colour list has moved: update this test");
  const engineColours = [...listed[1].matchAll(/"([a-z]+)"/g)].map((m) => m[1]);
  assert.equal(MARKER_COLOURS[0].id, "");
  assert.deepEqual(MARKER_COLOURS.slice(1).map((c) => c.id), engineColours);
});

test("a section moves before the previous marker, or after the next section (the end after the last)", () => {
  assert.deepEqual(sectionMoves(list, 0), { earlier: undefined, later: "chorus" });
  assert.deepEqual(sectionMoves(list, 1), { earlier: "intro", later: "" });
  assert.deepEqual(sectionMoves(list, 2), { earlier: "verse", later: undefined });
  assert.deepEqual(sectionMoves([at("only", 0)], 0), { earlier: undefined, later: undefined });
});
