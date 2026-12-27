// The engine's messages in Japanese (ui/src/i18n/engineText.ts). Run: node --test tests/ui
import { afterEach, test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { engineText, stepText, withEngineText } from "../../ui/src/i18n/engineText.ts";
import { setLanguage } from "../../ui/src/i18n/i18n.ts";
import { engine } from "../../ui/src/i18n/ja/engine.ts";
import { steps } from "../../ui/src/i18n/ja/steps.ts";

const root = path.join(import.meta.dirname, "..", "..");
afterEach(() => setLanguage("en"));

test("a message is shown in the window's language, names and numbers in their places", () => {
  assert.equal(engineText("That clip no longer exists."), "That clip no longer exists.");
  setLanguage("ja");
  assert.equal(engineText("That clip no longer exists."), "そのクリップはもうありません。");
  assert.equal(engineText("Keys already sends to Bus 1."), "KeysはすでにBus 1に送っています。");
  assert.equal(engineText("My $1 Song isn't at C:\\Songs\\My $1 Song.label any more."), "My $1 SongはC:\\Songs\\My $1 Song.labelにもうありません。");
  assert.equal(engineText("Something new.\nThat clip no longer exists."), "Something new.\nそのクリップはもうありません。");
});

test("undo steps: whole names first, then those with a name in them", () => {
  assert.equal(stepText("Add Track"), "Add Track");
  setLanguage("ja");
  assert.equal(stepText("Add Track"), "トラックを追加");
  assert.equal(stepText("Add Reverb"), "Reverbを追加");
  assert.equal(stepText("AI: quieter drums"), "AI: quieter drums");
});

test("replies: the error and the warnings, nothing else", () => {
  const reply = { ok: false as const, error: "Copy a clip first.", code: "x", warnings: ["Couldn't add a track.", "?"] };
  assert.equal(withEngineText(reply), reply);
  setLanguage("ja");
  assert.deepEqual(withEngineText(reply), { ok: false, error: "先にクリップをコピーしてください。", code: "x", warnings: ["トラックを追加できませんでした。", "?"] });
  const fine = { ok: true as const, name: "That clip no longer exists." };
  assert.equal(withEngineText(fine), fine);
});

test("a text's slots are the same in both languages", () => {
  const slots = (s: string) => [...s.matchAll(/\{(\w+)\}/g)].map((m) => m[1]);
  for (const [english, text] of [...Object.entries(engine), ...Object.entries(steps)]) assert.deepEqual([...new Set(slots(text))].sort(), [...new Set(slots(english))].sort(), english);
});

// Asked for by a command only code sends (a script, an outside agent), never by the window.
const notShown = /^(Say |Shortcuts are |A language is |A fade's curve is |A key's root |A clip's stretch quality |An AI turn |No AI turn |The assistant is working on a request; |The browser's state |The panels' sizes |The size is |Controller points |Each pitch edit |Drift is |Pitch edits can't |Quantize to |Recording over a clip |Stretch a clip to a range |Unknown )/;

test("every plain message of the engine is translated", () => {
  const folder = path.join(root, "engine", "daw");
  const missing: string[] = [];
  for (const file of fs.readdirSync(folder).filter((f) => f.endsWith(".cpp"))) {
    const code = fs.readFileSync(path.join(folder, file), "utf8");
    // fail ("…") and return "…", whole: a text built from pieces isn't checked.
    for (const [, literals, end] of code.matchAll(/(?:fail|return)\s*\(?\s*((?:"(?:[^"\\\n]|\\.)*"\s*|LABEL_PRODUCT_NAME\s*)+)(\)|;|,\s*")/g)) {
      const text = [...literals.matchAll(/"((?:[^"\\\n]|\\.)*)"|LABEL_PRODUCT_NAME/g)].map((m) => m[1] ?? "Label").join("").replace(/\\"/g, '"');
      if (end && / /.test(text) && /^[A-Z]/.test(text) && /[.?!]$/.test(text) && !(text in engine) && !notShown.test(text)) missing.push(`${file}: ${text}`);
    }
  }
  assert.deepEqual([...new Set(missing)], []);
});

test("every undo step the engine names is translated", () => {
  const code = fs.readFileSync(path.join(root, "engine", "daw", "Session.cpp"), "utf8");
  const missing = new Set<string>();
  for (const [, call] of code.matchAll(/beginEdit \(([^;]*);/g))
    // Whole names only: "Add " + name is one of the texts with a slot.
    for (const [, name] of call.matchAll(/"([A-Z][^"]*[a-z])"/g)) if (!(name in steps)) missing.add(name);
  assert.deepEqual([...missing], []);
});

// The other way: no translation is left over from a text the engine and the window no longer
// write. A text with {slots} is built from pieces ("name + " isn't at " + path"), so each piece
// between its slots must still be in a string literal of engine/ or ui/src (outside ui/src/i18n).
// The interface's own texts (ja/index.ts) are checked the same way in i18n.test.ts.
const product = JSON.parse(fs.readFileSync(path.join(root, "product.json"), "utf8")) as { name: string; projectExtension: string };
const macros: Record<string, string> = { LABEL_PRODUCT_NAME: product.name, LABEL_PROJECT_EXTENSION: product.projectExtension };
const sourceFiles = (dir: string, pattern: RegExp): string[] =>
  fs.readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
    e.isDirectory() ? sourceFiles(path.join(dir, e.name), pattern) : pattern.test(e.name) ? [path.join(dir, e.name)] : [],
  );
const unescape = (s: string) => s.replace(/\\(.)/g, (_, c: string) => (c === "n" ? "\n" : c === "t" ? "\t" : c));

/** Every string literal of the engine (C++ literals side by side joined, the product macros put
    in) and of the window, one per entry. */
const literals: string[] = [];
for (const file of sourceFiles(path.join(root, "engine"), /\.(cpp|h|mm)$/)) {
  const code = fs.readFileSync(file, "utf8");
  for (const [joined] of code.matchAll(/(?:(?:"(?:[^"\\\n]|\\.)*"|LABEL_PRODUCT_NAME|LABEL_PROJECT_EXTENSION)\s*)+/g))
    literals.push([...joined.matchAll(/"((?:[^"\\\n]|\\.)*)"|(LABEL_\w+)/g)].map((m) => (m[2] ? macros[m[2]] : unescape(m[1]))).join(""));
}
for (const file of sourceFiles(path.join(root, "ui", "src"), /\.tsx?$/).filter((f) => !/[\\/]i18n[\\/]/.test(f))) {
  const code = fs.readFileSync(file, "utf8");
  for (const m of code.matchAll(/"((?:[^"\\\n]|\\.)*)"|'((?:[^'\\\n]|\\.)*)'|`((?:[^`\\]|\\.)*)`/g)) literals.push(unescape(m[1] ?? m[2] ?? m[3]));
}
const everyLiteral = literals.join("\u0000");
const stillWritten = (text: string) => text.split(/\{\w+\}/).filter(Boolean).every((piece) => everyLiteral.includes(piece));

/** Texts the engine builds in a way the pieces can't follow. */
const builtOtherwise: Record<string, string> = {
  "Unfreeze {tracks} first: this moves its clips, and a frozen sound can't follow.": "Session.cpp picks \"its\" or \"their\" between the literals",
  "Unfreeze {tracks} first: this moves their clips, and a frozen sound can't follow.": "as above",
};

/** Texts nothing writes any more, kept until they are taken out (so this list should shrink). */
const leftOver: Record<string, string> = {
  "That input isn't available. Check Audio Settings.": "the engine says \"Check Settings.\" now",
  "Label couldn't open a microphone or audio input. Check that one is connected and that Windows allows apps to use the microphone, then choose it in Audio Settings.":
    "the engine says \"choose it in Settings.\" now",
  "Change Volume": "a fader's undo step is \"Track Volume\", \"Folder Volume\" or \"Volume\"",
  "Change Pan": "a pan knob's undo step is \"Pan\"",
};

test("the pieces of a text are found in the source, and a text that is gone isn't", () => {
  assert.ok(literals.length > 5000, `only ${literals.length} string literals read`);
  assert.ok(stillWritten("{name} isn't at {path} any more."));
  assert.ok(stillWritten("{file} isn't a Label song. Choose a .label folder (or the project.json inside it)."), "the product macros weren't put in");
  assert.ok(!stillWritten("{name} has gone somewhere nobody has written yet."));
});

for (const [name, list] of [["engine.ts", engine], ["steps.ts", steps]] as const) {
  test(`${name}: no translation is left over from a text that is gone`, () => {
    const gone = Object.keys(list).filter((text) => !stillWritten(text) && !(text in builtOtherwise) && !(text in leftOver));
    assert.deepEqual(gone, []);
  });
}

test("the texts known to be left over or built otherwise are still in the lists, and still not found", () => {
  for (const text of [...Object.keys(builtOtherwise), ...Object.keys(leftOver)]) {
    assert.ok(text in engine || text in steps, `${text}: no longer translated, take it off the list`);
    assert.ok(!stillWritten(text), `${text}: found in the source now, take it off the list`);
  }
});
