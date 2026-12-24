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
