// Which buses a mixer strip offers (ui/src/mixer/outputs.ts).
import assert from "node:assert/strict";
import { test } from "node:test";
import { busesFor } from "../../ui/src/mixer/outputs.ts";

const ids = (list: { id: string }[]) => list.map((b) => b.id).join();

test("a track can play into any bus; a bus not into itself or one that comes back to it", () => {
  const buses = [{ id: "drums", outputId: "rhythm" }, { id: "rhythm", outputId: "all" }, { id: "all" }, { id: "hall" }];
  assert.equal(ids(busesFor({ id: "kick" }, buses)), "drums,rhythm,all,hall");
  assert.equal(ids(busesFor(buses[0], buses)), "rhythm,all,hall");
  assert.equal(ids(busesFor(buses[2], buses)), "hall");
});

test("a circle in what the engine sent doesn't hang the menu", () => {
  const buses = [{ id: "a", outputId: "b" }, { id: "b", outputId: "a" }, { id: "c" }];
  assert.equal(ids(busesFor({ id: "kick" }, buses)), "a,b,c");
});
