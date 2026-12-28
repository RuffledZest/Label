// The user guide (docs/guide/*.md) names keys: "press **Ctrl+K**", "Alt+drag to move it". The shortcut
// sheet (? or F1, ui/src/help/shortcuts.ts with the keymap's commands) is where Label lists its keys. A key
// the guide names that isn't on the sheet was either moved or dropped (and the guide is wrong) or is one the
// sheet leaves out. This checks every key with a modifier (Ctrl, Shift, Alt, or a Mac's Cmd) that the guide
// names, and mouse actions with one ("Ctrl+click"). Keys without a modifier ("**R**") are left out: in the
// guide they can't be told from a button's name. The guide is read as text, as guideNames.test.ts does.
// Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { shortcutGroups } from "../../ui/src/help/shortcuts.ts";

const guide = join(import.meta.dirname, "../../docs/guide");
const pages = (): string[] => readdirSync(guide).filter((f) => f.endsWith(".md")).sort();

// Keys the guide names, handled where they act, that the sheet doesn't list yet. Each with where it is
// handled. When the sheet lists one, take it out of here (the last test says so).
const notOnSheet = new Map<string, string>([
  ["Shift+Tab", "keeps a lyric and moves to the note before (vocal-editor.md; PianoRoll.tsx's lyric box)"],
  ["Ctrl+←", "moves a sound's crossfade earlier in the Sounds lane (vocal-editor.md; SoundLane.tsx)"],
  ["Ctrl+→", "moves a sound's crossfade later in the Sounds lane (vocal-editor.md; SoundLane.tsx)"],
]);

const ARROWS: Record<string, string> = { Up: "↑", Down: "↓", Left: "←", Right: "→" };

/** One key as the sheet writes it: arrows as arrows, Esc as Escape, a Mac's Cmd as Ctrl. */
const asOnSheet = (key: string): string =>
  key.split("+").map((part, i) => (i === 0 && part === "Cmd" ? "Ctrl" : ARROWS[part] ?? (part === "Esc" ? "Escape" : part))).join("+");

/** The keys with a modifier that a page names, each once, as the sheet writes them. "Alt+Left/Right"
    is two keys. A full stop or comma after a key ends the sentence, unless it is the key ("Ctrl+,"). */
function keysNamed(md: string): string[] {
  const found = new Set<string>();
  for (const [raw] of md.matchAll(/\b(?:Ctrl|Shift|Alt|Cmd)\+[^\s*`()\[\];:]+/g)) {
    const key = raw.replace(/(?<=[^+])[.,]+$/, "");
    const plus = key.lastIndexOf("+");
    const [mods, last] = [key.slice(0, plus + 1), key.slice(plus + 1)];
    for (const part of last.split("/")) if (part) found.add(asOnSheet(mods + part));
  }
  return [...found];
}

/** Every key and mouse action on the sheet, one by one: "Alt+← / Alt+→ on a marker" gives Alt+←, Alt+→. */
function sheetKeys(): Set<string> {
  const keys = shortcutGroups().flatMap((g) => g.items.map((i) => i.keys));
  return new Set(keys.flatMap((k) => k.split(/\s+/)).filter((word) => word.includes("+") && word.length > 1));
}

test("the reader finds keys, mouse actions and pairs, as the sheet writes them", () => {
  assert.deepEqual(keysNamed("Press **Ctrl+K**, then Ctrl+Shift+P."), ["Ctrl+K", "Ctrl+Shift+P"]);
  assert.deepEqual(keysNamed("Ctrl+click strip names (Cmd+click on a Mac), or Alt+drag."), ["Ctrl+click", "Alt+drag"]);
  assert.deepEqual(keysNamed("press Alt+Left/Right on it, or **Alt+Up**."), ["Alt+←", "Alt+→", "Alt+↑"]);
  assert.deepEqual(keysNamed("Ctrl+= or Ctrl+- (Ctrl+0 puts it back); Settings is Ctrl+,."), ["Ctrl+=", "Ctrl+-", "Ctrl+0", "Ctrl+,"]);
  assert.deepEqual(keysNamed("Hold **Shift** while you drag, then press **R**."), []);
});

test("the guide names keys, so the check below has something to check", () => {
  const all = new Set(pages().flatMap((p) => keysNamed(readFileSync(join(guide, p), "utf8"))));
  assert.ok(all.size >= 20, `only ${all.size} keys found: has the guide's way of writing them changed?`);
  for (const key of ["Ctrl+Shift+P", "Ctrl+K", "Shift+R"]) assert.ok(all.has(key), `${key} not found in the guide`);
});

test("every key the guide names is on the shortcut sheet", () => {
  const sheet = sheetKeys();
  const missing = pages().flatMap((page) =>
    keysNamed(readFileSync(join(guide, page), "utf8"))
      .filter((key) => !sheet.has(key) && !notOnSheet.has(key))
      .map((key) => `${page}: ${key}`));
  assert.deepEqual(missing, [], "keys the guide names that the shortcut sheet doesn't list (a moved key, or one to add to ui/src/help/shortcuts.ts)");
});

test("the keys left off the sheet are still in the guide and still off the sheet", () => {
  const sheet = sheetKeys();
  const inGuide = new Set(pages().flatMap((p) => keysNamed(readFileSync(join(guide, p), "utf8"))));
  for (const [key, where] of notOnSheet) {
    assert.ok(inGuide.has(key), `${key} (${where}) isn't in the guide any more: take it out of notOnSheet`);
    assert.ok(!sheet.has(key), `${key} is on the sheet now: take it out of notOnSheet`);
  }
});
