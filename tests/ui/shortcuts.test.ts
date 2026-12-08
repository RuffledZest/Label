// The shortcut sheet (ui/src/help/shortcuts.ts) lists every key the app's handler acts on
// (useShortcuts in ui/src/App.tsx). Run: node --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { shortcutGroups } from "../../ui/src/help/shortcuts.ts";

const here = path.dirname(fileURLToPath(import.meta.url));
const app = fs.readFileSync(path.join(here, "../../ui/src/App.tsx"), "utf8");
const handler = app.slice(app.indexOf("function useShortcuts"));
const ctrlPart = handler.slice(handler.indexOf("if (ctrl) {"), handler.indexOf("if (e.altKey) return;"));
const plainPart = handler.slice(handler.indexOf("if (e.altKey) return;"));

const listed = shortcutGroups.flatMap((g) => g.items.flatMap((s) => s.keys.split(" / ").map((k) => k.trim().toLowerCase())));
const has = (key: string) => listed.some((k) => k === key || k.split(" / ").includes(key));

test("every Ctrl shortcut the app handles is on the sheet", () => {
  const keys = [...ctrlPart.matchAll(/key === "(.)"/g)].map((m) => m[1]);
  assert.ok(keys.length >= 10, `found only ${keys.length} Ctrl keys: has App.tsx's handler changed shape?`);
  for (const k of keys) {
    const shifted = new RegExp(`key === "${k.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")}"[^\\n]*e\\.shiftKey \\?`).test(ctrlPart);
    assert.ok(has(`ctrl+${k}`) || (shifted && has(`ctrl+shift+${k}`)), `Ctrl+${k.toUpperCase()} isn't on the shortcut sheet`);
  }
});

test("every single-key shortcut the app handles is on the sheet", () => {
  const keys = [...plainPart.matchAll(/(?:^|[^.])key === "(.)"/gm)].map((m) => m[1]);
  assert.ok(keys.length >= 6, `found only ${keys.length} keys: has App.tsx's handler changed shape?`);
  for (const k of keys) assert.ok(has(k), `${k.toUpperCase()} isn't on the shortcut sheet`);
  for (const named of ["Space", "Home", "Enter", "Escape", "Delete", "?", "F1"]) {
    if (plainPart.includes(`"${named}"`)) assert.ok(has(named.toLowerCase()), `${named} isn't on the shortcut sheet`);
  }
});

test("each shortcut has keys and a description", () => {
  for (const g of shortcutGroups) {
    assert.ok(g.items.length > 0, g.title);
    for (const s of g.items) assert.ok(s.keys.trim() && s.what.trim(), JSON.stringify(s));
  }
});
