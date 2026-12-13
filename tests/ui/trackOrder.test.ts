// Track order and colour (ui/src/arrange/trackOrder.ts; arranging step 4): where a dragged header
// lands, Alt+Up/Down, and the colour list, which must match the engine's (engine/daw/TrackOrder.cpp).
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { TRACK_COLOURS, dropTarget, moved, neighbourMove, stays } from "../../ui/src/arrange/trackOrder.ts";

// Drums 0-80, Bass 80-200 (with an automation lane open), Keys 200-280.
const rows = [
  { id: "drums", top: 0, bottom: 80 },
  { id: "bass", top: 80, bottom: 200 },
  { id: "keys", top: 200, bottom: 280 },
];
const ids = rows.map((r) => r.id);

test("a dragged header goes in front of the track whose middle it is above", () => {
  assert.deepEqual(dropTarget(rows, 10, "keys"), { before: "drums", lineY: 0 });
  assert.deepEqual(dropTarget(rows, 130, "keys"), { before: "bass", lineY: 80 });
  assert.deepEqual(dropTarget(rows, 150, "drums"), { before: "keys", lineY: 200 });
  // Below the last track's middle: to the end.
  assert.deepEqual(dropTarget(rows, 260, "drums"), { before: "", lineY: 280 });
  assert.deepEqual(dropTarget(rows, 900, "bass"), { before: "", lineY: 280 });
});

test("a drop that leaves the order as it is is no move", () => {
  assert.equal(dropTarget(rows, 10, "drums"), null); // in front of itself
  assert.equal(dropTarget(rows, 130, "drums"), null); // in front of the track after it
  assert.equal(dropTarget(rows, 260, "keys"), null); // the last, to the end
  assert.equal(dropTarget([], 10, "drums"), null);
});

test("Alt+Up and Alt+Down move one place, and stop at the ends", () => {
  assert.equal(neighbourMove(ids, "bass", -1), "drums");
  assert.equal(neighbourMove(ids, "drums", -1), null);
  assert.equal(neighbourMove(ids, "drums", 1), "keys");
  assert.equal(neighbourMove(ids, "bass", 1), "");
  assert.equal(neighbourMove(ids, "keys", 1), null);
  assert.equal(neighbourMove(ids, "nope", 1), null);
  // Each lands one place over.
  assert.deepEqual(moved(ids, "bass", neighbourMove(ids, "bass", -1)!), ["bass", "drums", "keys"]);
  assert.deepEqual(moved(ids, "drums", neighbourMove(ids, "drums", 1)!), ["bass", "drums", "keys"]);
  assert.deepEqual(moved(ids, "bass", neighbourMove(ids, "bass", 1)!), ["drums", "keys", "bass"]);
});

test("stays and moved agree", () => {
  for (const id of ids)
    for (const before of [...ids, ""])
      assert.equal(stays(ids, id, before), moved(ids, id, before).join() === ids.join(), `${id} before ${before || "end"}`);
});

test("the colours match the engine's list", () => {
  const here = path.dirname(fileURLToPath(import.meta.url));
  const cpp = fs.readFileSync(path.join(here, "..", "..", "engine", "daw", "TrackOrder.cpp"), "utf8");
  const engine = [...cpp.matchAll(/"(#[0-9a-f]{6})"/g)].map((m) => m[1]);
  assert.deepEqual(TRACK_COLOURS.map((c) => c.colour), engine);
  assert.equal(new Set(TRACK_COLOURS.map((c) => c.name)).size, TRACK_COLOURS.length);
});
