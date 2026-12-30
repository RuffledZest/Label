// The keys that act from a plugin's own window (fromPluginWindows in ui/src/keys/keymap.ts). A key
// the plugin leaves alone comes to the window as "plugin.key", described by the engine
// (describeKey in engine/daw/Session.cpp, read as text here), and App.tsx runs it only if its
// command is on that list. The list must hold app-wide commands that need no selection and change
// no clips or tracks, and each one's default keys, as the engine describes them, must come back
// as that command. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { chordOf, commandById, fromPluginWindows, keyCommands, resolve, type KeyCommand } from "../../ui/src/keys/keymap.ts";

const root = join(import.meta.dirname, "../..");
const session = readFileSync(join(root, "engine/daw/Session.cpp"), "utf8");
const describeKey = /juce::var describeKey \(const juce::KeyPress& pressed\)\s*\{([\s\S]*?)\n    \}/.exec(session)?.[1] ?? "";

/** The keys the engine names itself ({ juce::KeyPress::homeKey, "Home" }, ...). */
const engineNames = [...describeKey.matchAll(/juce::KeyPress::\w+Key, "(\w+)" \}/g)].map((m) => m[1]);

/** A default key, as describeKey sends it: a named key by its name, F1-F12 as such, Space as its
    character (" ", by its key code), any other key as its character in lower case. */
function asTheEngineSendsIt(chord: string) {
  const parts = chord.split("+");
  const key = parts.at(-1)!;
  const sent = key === "Space" ? " " : engineNames.includes(key) || /^F([1-9]|1[0-2])$/.test(key) ? key : key.toLowerCase();
  return { key: sent, ctrlKey: parts.includes("Ctrl"), metaKey: false, altKey: parts.includes("Alt"), shiftKey: parts.includes("Shift") };
}

test("the engine's description of a key is read", () => {
  assert.ok(describeKey.includes("getKeyCode"), "describeKey not found in Session.cpp");
  assert.ok(engineNames.length >= 10, `only ${engineNames.length} named keys found`);
  assert.match(session, /emit \("plugin\.key", describeKey \(key\)\)/);
});

test("every key the engine names is a key the window can read", () => {
  for (const name of engineNames) assert.equal(chordOf({ key: name, ctrlKey: false, metaKey: false, altKey: false, shiftKey: false }), name);
  for (let f = 1; f <= 12; f++) assert.equal(chordOf({ key: `F${f}`, ctrlKey: false, metaKey: false, altKey: false, shiftKey: false }), `F${f}`);
});

test("the engine sends the fields the window's plugin.key event names", () => {
  const protocol = readFileSync(join(root, "ui/src/bridge/protocol.ts"), "utf8");
  const declared = /"plugin\.key": \{([^}]*)\}/.exec(protocol)?.[1] ?? "";
  const fields = [...declared.matchAll(/(\w+): \w+/g)].map((m) => m[1]).sort();
  const sent = [...describeKey.matchAll(/\{ "(\w+)", /g)].map((m) => m[1]).sort();
  assert.deepEqual(fields, ["altKey", "ctrlKey", "key", "metaKey", "shiftKey"]);
  assert.deepEqual(sent, fields);
});

test("every command on the list is an app-wide key command, once", () => {
  assert.ok(fromPluginWindows.length > 0);
  assert.equal(new Set(fromPluginWindows).size, fromPluginWindows.length, "a command is listed twice");
  for (const id of fromPluginWindows) {
    const command = keyCommands.find((c) => c.id === id) as KeyCommand | undefined;
    assert.ok(command, `${id} is not a key command`);
    assert.equal(command.scope ?? "app", "app", `${id} acts only in the piano roll`);
  }
});

test("none of them edits clips, needs a selection, or changes the timeline's clips or tracks", () => {
  for (const id of fromPluginWindows) {
    const command: KeyCommand = commandById(id);
    assert.ok(!command.editsClips, `${id} edits clips`);
    assert.ok(!command.needsSelection, `${id} needs selected clips`);
    assert.notEqual(command.group, "Timeline", `${id} acts on the timeline's clips or tracks`);
  }
});

test("each one's default keys, as the engine sends them, run that command", () => {
  for (const id of fromPluginWindows)
    for (const chord of commandById(id).keys) {
      const pressed = asTheEngineSendsIt(chord);
      assert.equal(chordOf(pressed), chord, `${id}: ${chord} sent as ${JSON.stringify(pressed)}`);
      assert.equal(resolve(chord, {}), id, `${id}: ${chord}`);
    }
});

test("a key the user moved a command to runs it from a plugin's window too, and its old key doesn't", () => {
  const overrides = { save: ["Ctrl+Shift+W"] };
  assert.equal(resolve(chordOf(asTheEngineSendsIt("Ctrl+Shift+W"))!, overrides), "save");
  assert.equal(resolve(chordOf(asTheEngineSendsIt("Ctrl+S"))!, overrides), null);
});
