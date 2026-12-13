// The keyboard commands and the user's changes to their keys (ui/src/keys/keymap.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { assign, chordOf, conflictOf, keyCommands, keysFor, parseOverrides, reset, resolve } from "../../ui/src/keys/keymap.ts";

const press = (key: string, mods: { ctrl?: boolean; alt?: boolean; shift?: boolean; meta?: boolean } = {}) =>
  chordOf({ key, ctrlKey: !!mods.ctrl, metaKey: !!mods.meta, altKey: !!mods.alt, shiftKey: !!mods.shift });

test("key presses become chords", () => {
  assert.equal(press(" "), "Space");
  assert.equal(press("r"), "R");
  assert.equal(press("R", { shift: true }), "Shift+R");
  assert.equal(press("z", { ctrl: true, shift: true }), "Ctrl+Shift+Z");
  assert.equal(press("z", { meta: true, alt: true }), "Ctrl+Alt+Z"); // Cmd counts as Ctrl
  assert.equal(press("?", { shift: true }), "?"); // punctuation already shows Shift
  assert.equal(press(",", { ctrl: true }), "Ctrl+,");
  assert.equal(press("F1"), "F1");
  assert.equal(press("Delete"), "Delete");
  assert.equal(press("Shift", { shift: true }), null); // a modifier alone
  assert.equal(press("ArrowLeft"), null); // arrows move things where they act
});

test("no two commands share a default key", () => {
  const seen = new Map<string, string>();
  for (const c of keyCommands)
    for (const k of c.keys) {
      assert.ok(!seen.has(k), `${k}: ${seen.get(k)} and ${c.id}`);
      seen.set(k, c.id);
    }
});

test("defaults resolve; a change takes the key from the command that had it", () => {
  assert.equal(resolve("Space", {}), "togglePlay");
  assert.equal(resolve("Ctrl+Y", {}), "redo");
  assert.equal(conflictOf("K", "record", {}), "toggleMetronome");

  const changed = assign("K", "record", {});
  assert.deepEqual(changed, { record: ["K"], toggleMetronome: [] });
  assert.equal(resolve("K", changed), "record");
  assert.equal(resolve("R", changed), null);
  assert.deepEqual(keysFor("toggleMetronome", changed), []);

  // Reset gives record its R back, and takes K back from it for the metronome when that's reset.
  const back = reset("toggleMetronome", changed);
  assert.equal(resolve("K", back), "toggleMetronome");
  assert.deepEqual(keysFor("record", back), []);
  assert.deepEqual(reset("record", back), {});
});

test("a change back to the defaults isn't kept as a change", () => {
  assert.deepEqual(assign("Space", "togglePlay", { togglePlay: ["F5"] }), {});
});

test("stored changes are read back safely", () => {
  assert.deepEqual(parseOverrides({ record: ["F5"], nonsense: ["X"], save: "Ctrl+S", undo: [""] }), { record: ["F5"] });
  assert.deepEqual(parseOverrides(null), {});
});
