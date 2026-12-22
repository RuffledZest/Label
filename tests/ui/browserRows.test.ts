// The browser panel's rows and drags (ui/src/browser/items.ts), beyond tests/ui/browser.test.ts.
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { draggedItem, effectRows, instrumentRows, rowKey, setDragged, type BrowserItem, type Row } from "../../ui/src/browser/items.ts";

// Browser.tsx splits instruments from effects before these lists are made; items.ts ignores the flag.
const plugin = (name: string, vendor: string) => ({ id: `${vendor}/${name}`, name, vendor, instrument: true, format: "CLAP" });

test("places and instruments are known by what they are, not by their name", () => {
  const place: Row = { row: "place", place: { name: "Music", path: "C:\\Users\\me\\Music", added: false } };
  assert.equal(rowKey(place), "C:\\Users\\me\\Music");
  assert.equal(rowKey({ row: "heading", text: "Label" }), null);

  // A preset and a plugin with the same name, and two plugins with one name from two makers.
  const rows = instrumentRows([{ id: "keys", name: "Piano" }], [plugin("Piano", "Maker A"), plugin("Piano", "Maker B")], "");
  const keys = rows.map(rowKey).filter((k) => k !== null);
  assert.deepEqual(keys, ["instrument:keys", "instrument:Maker A/Piano", "instrument:Maker B/Piano"]);
});

test("an instrument and an effect with the same id are different rows", () => {
  const [, instrument] = instrumentRows([{ id: "same", name: "Same" }], [], "");
  const [, effect] = effectRows([{ id: "same", name: "Same" }], [], "");
  assert.notEqual(rowKey(instrument), rowKey(effect));
});

test("with nothing of Label's own to show, the list starts at the first maker", () => {
  const rows = instrumentRows([{ id: "keys", name: "Keys" }], [plugin("Serum", "Xfer")], "serum");
  assert.deepEqual(rows.map((r) => r.row), ["heading", "item"]);
  assert.deepEqual(rows[0], { row: "heading", text: "Xfer" });
  assert.deepEqual(rows[1], { row: "item", item: { type: "instrument", name: "Serum", plugin: "Xfer/Serum" }, detail: "CLAP" });

  const effects = effectRows([], [plugin("Pro-Q", "FabFilter")], "");
  assert.deepEqual(effects[0], { row: "heading", text: "FabFilter" });
  assert.deepEqual(effects[1], { row: "item", item: { type: "effect", name: "Pro-Q", plugin: "FabFilter/Pro-Q" }, detail: "CLAP" });
});

test("a search of two words finds a plugin by its maker's and its own name together, in any order", () => {
  const plugins = [plugin("Vital", "Vital Audio"), plugin("Serum", "Xfer")];
  assert.deepEqual(instrumentRows([], plugins, "audio vital").map((r) => (r.row === "item" ? r.item.name : null)), [null, "Vital"]);
  assert.deepEqual(instrumentRows([], plugins, "nothing like it"), []);
});

test("the item being dragged is kept until the drag ends", () => {
  setDragged(null);
  assert.equal(draggedItem(), null);
  const file: BrowserItem = { type: "file", kind: "audio", path: "C:/m/kick.wav", name: "kick.wav" };
  const effect: BrowserItem = { type: "effect", name: "EQ", effect: "eq" };
  setDragged(file);
  assert.equal(draggedItem(), file);
  setDragged(effect); // a second drag replaces the first
  assert.equal(draggedItem(), effect);
  setDragged(null);
  assert.equal(draggedItem(), null);
});
