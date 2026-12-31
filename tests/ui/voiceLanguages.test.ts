import assert from "node:assert/strict";
import { test } from "node:test";
import { languageChoices, languageName } from "../../ui/src/vocal/languages.ts";
import { lineText } from "../../ui/src/vocal/lyricLines.ts";

test("a track sings Japanese or English, and what else its voice names", () => {
  assert.deepEqual(languageChoices(undefined, "ja"), ["ja", "en"]);
  assert.deepEqual(languageChoices(["en", "ja", "zh", "ko"], "ja"), ["ja", "en", "ko", "zh"]);
});

test("the language a track has stays in the list when its voice changes", () => {
  assert.deepEqual(languageChoices(["en"], "zh"), ["ja", "en", "zh"]);
});

test("languages go by name, and one that has none by its code", () => {
  assert.equal(languageName("ja"), "Japanese");
  assert.match(languageName("zh"), /Chinese/);
  assert.equal(languageName("not a code"), "not a code");
});

test("lines in other languages keep the space between syllables", () => {
  assert.equal(lineText(["ni", "hao", "+", "ma"], "zh"), "ni hao ma");
  assert.equal(lineText(["さ", "く", "ら"], "ja"), "さくら");
});
