// The browser's arrow keys before a row is chosen, and in a list of headings only
// (ui/src/browser/items.ts nextRow). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { instrumentRows, nextRow } from "../../ui/src/browser/items.ts";

const plugin = (name: string, vendor: string) => ({ id: `${vendor}/${name}`, name, vendor, instrument: true, format: "VST3" });
// [Label] Keys [Xfer] Serum
const rows = instrumentRows([{ id: "keys", name: "Keys", group: "" }], [plugin("Serum", "Xfer")], "");

test("with no row chosen, Up goes to the last row and Down to the first", () => {
  assert.deepEqual(rows.map((r) => r.row), ["heading", "item", "heading", "item"]);
  assert.equal(nextRow(rows, -1, "up"), 3);
  assert.equal(nextRow(rows, -1, "down"), 1);
});

test("Home and End work with no row chosen", () => {
  assert.equal(nextRow(rows, -1, "first"), 1);
  assert.equal(nextRow(rows, -1, "last"), 3);
});

test("a list of headings only has nowhere to go", () => {
  const headings = rows.filter((r) => r.row === "heading");
  assert.equal(headings.length, 2);
  for (const key of ["up", "down", "first", "last"] as const) assert.equal(nextRow(headings, -1, key), null, key);
});
