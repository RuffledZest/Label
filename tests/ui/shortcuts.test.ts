// The shortcut sheet (ui/src/help/shortcuts.ts) and the app's key handler (useShortcuts in
// ui/src/App.tsx) both work from the keymap (ui/src/keys/keymap.ts). Run: node --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { shortcutGroups } from "../../ui/src/help/shortcuts.ts";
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
