// The commands the window sends (Command in ui/src/bridge/protocol.ts) against the commands the
// engine handles: Bridge::handle in engine/bridge/Bridge.cpp and Session::handle in
// engine/daw/Session.cpp for the app, PluginBridge in engine/plugin/PluginBridge.cpp for the Label
// Vocal plugin's editor. TypeScript checks only the window's side, so a command renamed in one place
// would reach the engine as one it doesn't know. Both sides are read as text: the members of the
// Command union and the engine's `type == "..."` (and `type != "..."`) checks.
// Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";

const read = (path: string) => readFileSync(join(import.meta.dirname, "../..", path), "utf8");
const protocol = read("ui/src/bridge/protocol.ts");

/** The body of `export type <name> = ...` up to the next export. */
function declaration(name: string): string {
  const start = protocol.indexOf(`export type ${name} =`);
  assert.ok(start >= 0, `${name} not found in ui/src/bridge/protocol.ts`);
  const end = protocol.indexOf("\nexport ", start + 1);
  return protocol.slice(start, end < 0 ? undefined : end);
}

/** The type of each member of Command: `| { type: "x"; ... }` or `| ({ type: "x" } & ...)`. A name
    may be there more than once (track.add, clip.move and edit.jump take other fields). */
const commands = new Set([...declaration("Command").matchAll(/^\s*\|\s*\(?\{\s*type:\s*"([\w.]+)"/gm)].map((m) => m[1]));

/** The command names a file of the engine checks for. */
const checked = (path: string) => new Set([...read(path).matchAll(/\btype\s*[!=]=\s*"([\w.]+)"/g)].map((m) => m[1]));

const app = new Set([...checked("engine/bridge/Bridge.cpp"), ...checked("engine/daw/Session.cpp")]);
const plugin = checked("engine/plugin/PluginBridge.cpp");

/** Commands only the Label Vocal plugin's editor sends (ui/src/plugin/PluginApp.tsx), so only
    PluginBridge handles them. */
const PLUGIN_ONLY: Record<string, string> = {
  "plugin.state": "the editor asks for its part and voice; the app's window gets the song from project.state",
  "vocal.importMidi": "the editor's Import MIDI… button uses a MIDI file's notes and lyrics",
};

test("both sides were read", () => {
  assert.ok(commands.size > 200, `only ${commands.size} commands read from Command`);
  assert.ok(commands.has("app.info") && commands.has("ai.endTurn"), "the first or last member of Command was missed");
  assert.ok(app.size > 200, `only ${app.size} commands read from the engine`);
  assert.ok(plugin.has("ui.ready") && plugin.has("edit.redo"), "PluginBridge's commands weren't found");
});

test("the engine handles every command the window can send", () => {
  const unknown = [...commands].filter((type) => !app.has(type) && !(type in PLUGIN_ONLY));
  assert.deepEqual(unknown, [], "in Command, but neither Bridge.cpp nor Session.cpp checks for it");
});

test("the plugin-only commands are still the plugin's alone", () => {
  for (const [type, why] of Object.entries(PLUGIN_ONLY)) {
    assert.ok(commands.has(type), `${type} is no longer in Command (${why})`);
    assert.ok(plugin.has(type), `PluginBridge.cpp no longer handles ${type}`);
    assert.ok(!app.has(type), `the app handles ${type} now: take it off PLUGIN_ONLY`);
  }
});

test("the engine checks for no command the window can't send", () => {
  assert.deepEqual([...app].filter((type) => !commands.has(type)), [], "Bridge.cpp or Session.cpp checks for a name Command doesn't have");
  assert.deepEqual([...plugin].filter((type) => !commands.has(type)), [], "PluginBridge.cpp checks for a name Command doesn't have");
});

test("a frozen track refuses real commands", () => {
  // Session::frozenTargetOf's list of commands that change a frozen track's sound. A misspelt
  // name there would let that command change a frozen track without unfreezing it.
  const list = /static const juce::StringArray locked\s*\{([\s\S]*?)\};/.exec(read("engine/daw/Session.cpp"))?.[1];
  assert.ok(list, "the locked list in Session::frozenTargetOf wasn't found");
  const locked = [...list.matchAll(/"([\w.]+)"/g)].map((m) => m[1]);
  assert.ok(locked.length > 40, `only ${locked.length} names read from the locked list`);
  assert.deepEqual(locked.filter((type) => !commands.has(type)), []);
  assert.deepEqual(locked.filter((type) => !app.has(type)), [], "a locked command the app doesn't handle");
});

test("commands the engine makes itself are ones it handles", () => {
  // The assistant's tools (engine/ai/Tools.cpp) and a few drops (Session.cpp) build a command as
  // { "type", "x.y" } and hand it to Session::handle.
  for (const path of ["engine/ai/Tools.cpp", "engine/daw/Session.cpp"]) {
    const made = [...new Set([...read(path).matchAll(/\{\s*"type",\s*"(\w+\.[\w.]+)"\s*\}/g)].map((m) => m[1]))];
    assert.ok(made.length > 0, `no commands found in ${path}`);
    assert.deepEqual(made.filter((type) => !app.has(type)), [], path);
  }
});

test("every reply payload belongs to a command", () => {
  // Replies isn't tied to Command's names, so a reply left behind by a renamed command would
  // still type-check.
  const replies = /export type Replies = \{([\s\S]*?)\n\};/.exec(protocol)?.[1];
  assert.ok(replies, "Replies not found in ui/src/bridge/protocol.ts");
  const keys = [...replies.matchAll(/^\s*"([\w.]+)":/gm)].map((m) => m[1]);
  assert.ok(keys.length > 50, `only ${keys.length} replies read`);
  assert.deepEqual(keys.filter((type) => !commands.has(type)), []);
});
