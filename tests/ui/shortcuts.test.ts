// The shortcut sheet (ui/src/help/shortcuts.ts) and the app's key handler (useShortcuts in
// ui/src/App.tsx) both work from the keymap (ui/src/keys/keymap.ts). Run: node --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { placeShortcuts, shortcutGroups } from "../../ui/src/help/shortcuts.ts";
import { keyCommands } from "../../ui/src/keys/keymap.ts";

const here = path.dirname(fileURLToPath(import.meta.url));
const app = fs.readFileSync(path.join(here, "../../ui/src/App.tsx"), "utf8");
const handler = app.slice(app.indexOf("function useShortcuts"));

test("every command is on the sheet with its keys", () => {
  const items = shortcutGroups().flatMap((g) => g.items);
  for (const c of keyCommands)
    assert.ok(items.some((s) => s.what === c.label && s.keys === c.keys.join(" / ")), `${c.label} (${c.keys.join(" / ")}) isn't on the sheet`);
});

test("the sheet shows the user's keys", () => {
  const items = shortcutGroups({ record: ["Shift+F5"], toggleLoop: [] }).flatMap((g) => g.items);
  assert.ok(items.some((s) => s.what === "Record into armed tracks" && s.keys === "Shift+F5"));
  assert.ok(items.some((s) => s.what === "Loop on or off" && s.keys === "No key"));
});

test("the app's handler acts on the keymap, not on keys of its own", () => {
  assert.match(handler, /chordOf\(e\)/);
  assert.match(handler, /resolve\(chord/);
  // The only key it looks at itself: Home/End stay with a focused slider.
  const own = [...handler.matchAll(/e\.key === "([^"]+)"/g)].map((m) => m[1]);
  assert.deepEqual([...new Set(own)].sort(), ["End", "Home"]);
});

test("the piano roll's handler acts on the keymap too, looking only at Escape and the arrows itself", () => {
  const roll = fs.readFileSync(path.join(here, "../../ui/src/pianoroll/PianoRoll.tsx"), "utf8");
  const keys = roll.slice(roll.indexOf("// ---- Keyboard"), roll.indexOf("// ---- Notes: create"));
  assert.match(keys, /currentKeyOverrides\(\)/);
  assert.match(keys, /resolve\(chord, overrides, "pianoRoll"\)/);
  const own = [...keys.matchAll(/e\.key(?:\.toLowerCase\(\))? === "([^"]+)"/g)].map((m) => m[1]);
  assert.deepEqual([...new Set(own)].sort(), ["ArrowDown", "ArrowUp", "Escape"]);
});

test("each shortcut has keys and a description", () => {
  for (const g of shortcutGroups()) {
    assert.ok(g.items.length > 0, g.title);
    for (const s of g.items) assert.ok(s.keys.trim() && s.what.trim(), JSON.stringify(s));
  }
});

test("keys that act in one place follow the commands of the group they share", () => {
  const sheet = shortcutGroups();
  for (const place of placeShortcuts) {
    const group = sheet.find((g) => g.title === place.title);
    assert.ok(group, place.title);
    const commands = keyCommands.filter((c) => c.group === place.title).length;
    assert.deepEqual(group.items.slice(commands), place.items, place.title); // after its commands, in order
  }
  // A place group with no commands of its own comes after every command group.
  const commandGroups = new Set(keyCommands.map((c) => c.group));
  const titles = sheet.map((g) => g.title);
  const lastCommandGroup = Math.max(...[...commandGroups].map((t) => titles.indexOf(t)));
  for (const place of placeShortcuts)
    if (!commandGroups.has(place.title)) assert.ok(titles.indexOf(place.title) > lastCommandGroup, place.title);
});

test("the sheet shows each group once and each shortcut once in it", () => {
  const sheet = shortcutGroups();
  assert.equal(new Set(sheet.map((g) => g.title)).size, sheet.length);
  for (const g of sheet) {
    const lines = g.items.map((s) => `${s.keys} | ${s.what}`);
    assert.equal(new Set(lines).size, lines.length, g.title);
  }
});
