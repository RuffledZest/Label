// The assistant's tools (makeTools in engine/ai/Tools.cpp) against the lines the chat panel shows
// for them (describeTool and readsOnly in ui/src/assistant/describeTool.ts). A tool added to the
// engine with no line of its own still shows, but as "Used <its name>", and a reading tool left out
// of readsOnly shows as if it had changed the song. The engine's side is read as text: each tool is
// an entry of makeTools that starts a line with `{ "name", "Description…"`, a sentence starting with
// a capital letter (an argument's entry takes a value, and a schema's own "description" key is never
// first on its line). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { describeTool, readsOnly } from "../../ui/src/assistant/describeTool.ts";

const read = (path: string) => readFileSync(join(import.meta.dirname, "../..", path), "utf8");

/** The body of makeTools(), up to the static list built from it. */
function makeToolsBody(): string {
  const source = read("engine/ai/Tools.cpp");
  const start = source.indexOf("std::vector<Tool> makeTools()");
  const end = source.indexOf("static const std::vector<Tool> all", start);
  assert.ok(start >= 0 && end > start, "makeTools() not found in engine/ai/Tools.cpp");
  return source.slice(start, end);
}

const body = makeToolsBody();

/** Each tool's name and the first words of its description. */
const tools = new Map([...body.matchAll(/^\s*\{ "([a-z_]+)",\s*"([A-Z][^"]*)/gm)].map((m) => [m[1], m[2]]));

/** The tools describeTool has a case of its own for. */
const described = new Set([...read("ui/src/assistant/describeTool.ts").matchAll(/case "([a-z_]+)":/g)].map((m) => m[1]));

/** Tools that have no line of their own yet, so the panel shows "Used <name>". Take one off this
    list when describeTool gets a case for it. */
const NOT_DESCRIBED_YET: string[] = [];

/** The effects add_effect takes, from its oneOf list. */
const addEffectChoices = (): string[] => {
  const at = body.indexOf('{ "add_effect",');
  const list = body.slice(at).match(/oneOf \("The effect\.", \{([^}]*)\}/);
  assert.ok(at >= 0 && list, "add_effect's effects not found");
  return [...list[1].matchAll(/"([a-z]+)"/g)].map((m) => m[1]);
};

/** What measure_sound can measure, from its oneOf list. */
const measureChoices = (): string[] => {
  const at = body.indexOf('{ "measure_sound",');
  const list = body.slice(at).match(/\{ "what", oneOf \("[^"]*", \{([^}]*)\}/);
  assert.ok(at >= 0 && list, "measure_sound's choices not found");
  return [...list[1].matchAll(/"([a-z]+)"/g)].map((m) => m[1]);
};

test("both sides were read", () => {
  assert.ok(tools.size >= 40, `only ${tools.size} tools found in makeTools()`);
  assert.ok(described.size >= 30, `only ${described.size} cases found in describeTool`);
  for (const known of ["get_song", "set_notes", "add_effect", "set_voice"]) assert.ok(tools.has(known), known);
});

test("every line describeTool has is for a tool the engine offers", () => {
  assert.deepEqual([...described].filter((name) => !tools.has(name)), []);
});

test("every tool the engine offers has a line of its own, apart from the known ones", () => {
  const missing = [...tools.keys()].filter((name) => !described.has(name) && !NOT_DESCRIBED_YET.includes(name));
  assert.deepEqual(missing, [], "add a case to describeTool for each, or put it in NOT_DESCRIBED_YET with the reason");
});

test("the known ones are still tools, still without a line, and read as 'Used …'", () => {
  for (const name of NOT_DESCRIBED_YET) {
    assert.ok(tools.has(name), `${name} is no longer a tool: take it off the list`);
    assert.ok(!described.has(name), `${name} has a line now: take it off the list`);
    assert.equal(describeTool(name, {}), `Used ${name.replace(/_/g, " ")}`);
  }
});

test("the tools that only read are left out of the activity list, and they are real tools", () => {
  const reading = [...tools].filter(([, description]) => /^(Reads|Lists) /.test(description)).map(([name]) => name);
  assert.ok(reading.length >= 4, `only ${reading.length} reading tools found`);
  for (const name of reading) assert.ok(readsOnly(name), `${name} only reads, but the activity list would show it`);
  for (const name of ["get_song", "get_notes", "get_effect", "list_voices"]) assert.ok(tools.has(name), name);
});

test("a tool that changes the song is never left out of the activity list", () => {
  const changing = [...tools].filter(([, description]) => /^(Adds|Sets|Deletes|Removes|Moves|Renames|Replaces|Changes) /.test(description));
  assert.ok(changing.length >= 15, `only ${changing.length} changing tools found`);
  for (const [name] of changing) assert.ok(!readsOnly(name), name);
});

test("every effect the assistant can add is named as Label names it", () => {
  const choices = addEffectChoices();
  assert.ok(choices.length >= 10, `only ${choices.length} effects found`);
  for (const effect of choices) {
    const line = describeTool("add_effect", { effect, track_id: "t1" });
    assert.notEqual(line, "Added an effect", `${effect} has no name in describeTool's effectNames`);
    assert.match(line, /^Added [A-Z]/, effect);
  }
});

test("each thing measure_sound can measure reads as its own line", () => {
  const choices = measureChoices();
  assert.ok(choices.length >= 3, `only ${choices.length} choices found`);
  const lines = choices.map((what) => describeTool("measure_sound", { what }));
  for (const [i, line] of lines.entries()) assert.doesNotMatch(line, /^Used /, choices[i]);
  assert.equal(new Set(lines).size, choices.length, `two choices share a line: ${lines.join(" / ")}`);
  assert.equal(describeTool("measure_sound", {}), describeTool("measure_sound", { what: choices[0] }), "no choice reads as the first (the default)");
});
