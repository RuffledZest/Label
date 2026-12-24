// Finding a command by name (ui/src/keys/commandSearch.ts), and that the finder lists all the menus have.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { test } from "node:test";
import { findCommands, withUsed, type Findable } from "../../ui/src/keys/commandSearch.ts";
import { keyCommands } from "../../ui/src/keys/keymap.ts";
import { MENU_COMMANDS } from "../../ui/src/keys/menuCommands.ts";

const command = (label: string, group = "Song", also?: string): Findable => ({ id: label, label, group, also, run: () => {} });
const list = [command("Export"), command("Export MIDI…"), command("Add Compressor to Bass", "Effects"), command("Mixer", "Windows and panels"), command("Decompress"), command("Café")];
const labels = (typed: string, recent?: string[]) => findCommands(list, typed, recent).map((c) => c.label);

test("nothing typed lists them all, those used last first", () => {
  assert.deepEqual(labels(""), list.map((c) => c.label));
  assert.deepEqual(labels(" ", ["Mixer", "Export"]).slice(0, 3), ["Mixer", "Export", "Export MIDI…"]);
});

test("every word has to be there, in any order; a word's start fits better than its middle", () => {
  assert.deepEqual(labels("midi exp"), ["Export MIDI…"]);
  assert.deepEqual(labels("comp"), ["Add Compressor to Bass", "Decompress"]);
  assert.deepEqual(labels("comp bass"), ["Add Compressor to Bass"]);
  assert.deepEqual(labels("nothing like it"), []);
});

test("its group and its English name find it too, and accents don't matter", () => {
  assert.deepEqual(labels("effects"), ["Add Compressor to Bass"]);
  assert.deepEqual(labels("cafe"), ["Café"]);
  assert.deepEqual(findCommands([command("書き出し", "ソング", "Export")], "export").length, 1);
});

test("what was used last is first, once", () => {
  assert.deepEqual(withUsed(["a", "b"], "b"), ["b", "a"]);
  assert.equal(withUsed(["1", "2", "3", "4", "5", "6", "7", "8"], "9").length, 8);
});

test("the finder has every entry of the File and Edit menus", () => {
  const read = (file: string) => readFileSync(new URL(`../../ui/src/${file}`, import.meta.url), "utf8");
  const menus = [...read("transport/TransportBar.tsx").matchAll(/onSelect: (?:\(\) => void )?actions\.(\w+)/g)].map((m) => m[1]);
  assert.ok(menus.length > 20, `only ${menus.length} menu entries found: is the search broken?`);
  const known = new Set<string>([...keyCommands.map((c) => c.id), ...MENU_COMMANDS.map((c) => c.action), "openRecent"]);
  assert.deepEqual(menus.filter((m) => !known.has(m)), []);
});
