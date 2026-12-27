// The keyboard commands and the user's changes to their keys (ui/src/keys/keymap.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { assign, chordOf, commandById, conflictOf, conflictsOf, keyCommands, keysFor, parseOverrides, reset, resolve, resolveInNotes } from "../../ui/src/keys/keymap.ts";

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

test("no two commands that act in the same place share a default key", () => {
  for (const c of keyCommands) for (const k of c.keys) assert.equal(conflictOf(k, c.id, {}), null, `${k}: ${c.id} and ${conflictOf(k, c.id, {})}`);
});

test("Shift held in the piano roll acts as the key alone, unless the app has that chord", () => {
  assert.equal(resolveInNotes("S", {}), "notesSplit");
  assert.equal(resolveInNotes("Shift+S", {}), null); // the app's: solo
  assert.equal(resolveInNotes("Shift+J", {}), "notesJoin");
  assert.equal(resolveInNotes("Ctrl+Shift+V", {}), "notesPaste");
  assert.equal(resolveInNotes("Shift+S", { soloTrack: [] }), "notesSplit");
});

test("the piano roll's keys: its own handler's, shared only with clip commands that wait while it's open", () => {
  assert.equal(resolve("Ctrl+D", {}), "duplicate");
  assert.equal(resolve("Ctrl+D", {}, "pianoRoll"), "notesDuplicate");
  assert.equal(resolve("Space", {}, "pianoRoll"), null); // play is the app's, in the piano roll too
  assert.equal(conflictOf("Space", "notesQuantize", {}), "togglePlay");
  assert.equal(conflictOf("Q", "toggleLoop", {}), "notesQuantize"); // the loop key would act there too
  assert.equal(conflictOf("Ctrl+D", "notesQuantize", {}), "notesDuplicate"); // not the clip duplicate
  assert.equal(conflictOf("J", "duplicate", {}), null); // a clip command waits while the piano roll is open

  // Q for the loop takes it from quantize (both act in the piano roll); quantize then has no key.
  const changed = assign("Q", "toggleLoop", {});
  assert.deepEqual(changed, { toggleLoop: ["Q"], notesQuantize: [] });
  assert.equal(resolve("Q", changed, "pianoRoll"), null);
  assert.equal(resolve("Q", changed), "toggleLoop");
  assert.deepEqual(reset("notesQuantize", changed), { toggleLoop: [] });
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

test("a key the user saved before the piano roll's keys could change stays theirs", () => {
  const read = parseOverrides({ toggleMixer: ["N"] });
  assert.deepEqual(read, { toggleMixer: ["N"], toolNotes: [] });
  assert.equal(resolve("N", read, "pianoRoll"), null);
});

test("a conflict names every command that loses the key", () => {
  assert.deepEqual(conflictsOf("Ctrl+C", "toggleLoop", {}).sort(), ["copy", "notesCopy"]);
  assert.deepEqual(assign("Ctrl+C", "toggleLoop", {}), { toggleLoop: ["Ctrl+C"], copy: [], notesCopy: [] });
});

// A chord as the key press that makes it ("Ctrl+Shift+Z" -> Ctrl, Shift and "z").
const parse = (chord: string) => {
  const parts = chord.split(/(?<=[^+])\+(?=.)/); // "Ctrl++" is Ctrl and "+"
  const key = parts[parts.length - 1];
  const mods = new Set(parts.slice(0, -1));
  return { key: key === "Space" ? " " : key, ctrlKey: mods.has("Ctrl"), metaKey: false, altKey: mods.has("Alt"), shiftKey: mods.has("Shift") };
};

test("each command has its own id, label and default keys, found by its id", () => {
  assert.equal(new Set(keyCommands.map((c) => c.id)).size, keyCommands.length); // a repeated id would hide the second
  for (const c of keyCommands) {
    assert.equal(commandById(c.id), c);
    assert.ok(c.label.trim(), c.id);
    for (const k of c.keys) assert.equal(chordOf(parse(k)), k, `${c.id}: ${k} can't be typed`);
  }
});
