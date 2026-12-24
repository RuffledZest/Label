// The browser panel's lists (ui/src/browser/items.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { effectRows, fileRows, formatLength, formatSize, instrumentRows, matches, nextRow, parentOf, rowKey, type Row } from "../../ui/src/browser/items.ts";

const plugin = (name: string, vendor: string, instrument = false) => ({ id: `${vendor}/${name}`, name, vendor, instrument, format: "VST3" });
const text = (rows: Row[]) =>
  rows.map((r) => (r.row === "heading" ? `[${r.text}]` : r.row === "folder" ? `${r.folder.name}/` : r.row === "place" ? r.place.name : r.item.name));

test("a search finds every word, in any order and case", () => {
  assert.ok(matches("Kick 808 Deep.wav", "deep kick"));
  assert.ok(!matches("Kick 808.wav", "kick snare"));
  assert.ok(matches("anything", ""));
  assert.ok(matches("うたごえ.wav", "ごえ"));
});

test("a folder's rows: folders, then files, each with its size or what it is", () => {
  const folders = [{ name: "Drums", path: "C:/m/Drums" }, { name: "Bass", path: "C:/m/Bass" }];
  const files = [
    { name: "drum loop.wav", path: "C:/m/drum loop.wav", kind: "audio" as const, bytes: 4404019 },
    { name: "My Song", path: "C:/m/My Song.label", kind: "song" as const, bytes: 0 },
  ];
  const rows = fileRows(folders, files, "");
  assert.deepEqual(text(rows), ["Drums/", "Bass/", "drum loop.wav", "My Song"]);
  assert.deepEqual(rows.slice(2).map((r) => r.row === "item" && r.detail), ["4.2 MB", "Song"]);
  assert.deepEqual(text(fileRows(folders, files, "drum")), ["Drums/", "drum loop.wav"]);
});

test("sizes read as Explorer says them", () => {
  assert.deepEqual([0, 900, 2048, 1048576, 47185920, 3221225472].map(formatSize), ["0 B", "900 B", "2 KB", "1.0 MB", "45 MB", "3.0 GB"]);
});

test("lengths: a hit in hundredths, a loop in tenths, a song in minutes", () => {
  assert.deepEqual([0.001, 0.35, 0.996, 4.24, 59.9, 59.97, 84.2, 3599.6, 3750].map(formatLength), ["0.01 s", "0.35 s", "1.0 s", "4.2 s", "59.9 s", "1:00", "1:24", "1:00:00", "1:02:30"]);
});

test("instruments and effects: Label's own first, then plugins by maker, both in order", () => {
  const presets = [{ id: "keys", name: "Keys", group: "" }, { id: "bass", name: "Bass", group: "" }];
  const plugins = [plugin("Vital", "Vital Audio", true), plugin("Serum", "Xfer", true), plugin("Dexed", "", true), plugin("Cthulhu", "Xfer", true)];
  assert.deepEqual(text(instrumentRows(presets, plugins, "")), ["[Label]", "Keys", "Bass", "[Other]", "Dexed", "[Vital Audio]", "Vital", "[Xfer]", "Cthulhu", "Serum"]);
  assert.deepEqual(text(instrumentRows(presets, plugins, "xfer")), ["[Xfer]", "Cthulhu", "Serum"]);
  const [, eq] = effectRows([{ id: "eq", name: "EQ" }], [], "");
  assert.deepEqual(eq, { row: "item", item: { type: "effect", name: "EQ", effect: "eq" }, detail: "" });
  assert.deepEqual(effectRows([{ id: "eq", name: "EQ" }], [], "zzz"), []);
});

test("the arrow keys pass over headings and stop at the ends", () => {
  const rows = instrumentRows([{ id: "keys", name: "Keys", group: "" }], [plugin("Serum", "Xfer", true)], ""); // [Label] Keys [Xfer] Serum
  assert.equal(nextRow(rows, -1, "down"), 1);
  assert.equal(nextRow(rows, 1, "down"), 3);
  assert.equal(nextRow(rows, 3, "down"), null);
  assert.equal(nextRow(rows, 3, "up"), 1);
  assert.equal(nextRow(rows, 1, "up"), null); // only a heading above
  assert.equal(nextRow(rows, 3, "first"), 1);
  assert.equal(nextRow(rows, 1, "last"), 3);
  assert.equal(nextRow([], -1, "down"), null);
});

test("the folder above, up to the top of a drive, a share or the file system", () => {
  const up = (path: string) => {
    const all: string[] = [];
    for (let p = parentOf(path); p !== null; p = parentOf(p)) all.push(p);
    return all;
  };
  assert.deepEqual(up("C:\\Users\\me\\Music"), ["C:\\Users\\me", "C:\\Users", "C:\\"]);
  assert.deepEqual(up("\\\\nas\\audio\\Loops\\808"), ["\\\\nas\\audio\\Loops", "\\\\nas\\audio"]);
  assert.deepEqual(up("/home/me/Music"), ["/home/me", "/home", "/"]);
  assert.equal(parentOf("D:\\Loops\\"), "D:\\");
});

test("a row is known by what it is, not where it is", () => {
  const files = [{ name: "a.wav", path: "C:/m/a.wav", kind: "audio" as const, bytes: 1 }];
  const [folder, file] = fileRows([{ name: "Drums", path: "C:/m/Drums" }], files, "");
  assert.deepEqual([rowKey(folder), rowKey(file)], ["C:/m/Drums", "C:/m/a.wav"]);
  const keys = effectRows([{ id: "eq", name: "EQ" }], [plugin("EQ", "Maker")], "").map(rowKey);
  assert.deepEqual(keys, [null, "effect:eq", null, "effect:Maker/EQ"]);
});

test("Label's library is listed by group, and a search finds a group's sounds", () => {
  const presets = [{ id: "keys", name: "Keys", group: "" }, { id: "organ", name: "Organ", group: "Keys" }, { id: "warm-pad", name: "Warm Pad", group: "Pads" }, { id: "air-pad", name: "Air Pad", group: "Pads" }];
  assert.deepEqual(text(instrumentRows(presets, [], "")), ["[Label]", "Keys", "[Keys]", "Organ", "[Pads]", "Warm Pad", "Air Pad"]);
  assert.deepEqual(text(instrumentRows(presets, [], "pads")), ["[Label]", "[Pads]", "Warm Pad", "Air Pad"]);
});
