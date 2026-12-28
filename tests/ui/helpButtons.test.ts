// The panels' "?" buttons (ui/src/help/HelpButton.tsx) each show one topic's card (ui/src/help/topics.ts).
// A topic no panel shows is a card nobody can open; a panel naming a topic that isn't in TOPICS would
// fail the type check, but a panel that loses its button wouldn't be noticed. Panels are read as text,
// as effects.test.ts does. Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import "./hooks/ts-resolve.ts"; // topics.ts imports "../i18n/i18n" without an extension
import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { join, relative } from "node:path";

const { TOPICS } = await import("../../ui/src/help/topics.ts");

const ui = join(import.meta.dirname, "../../ui/src");
const sources = (dir: string): string[] =>
  readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
    e.isDirectory() ? sources(join(dir, e.name)) : e.name.endsWith(".tsx") ? [join(dir, e.name)] : []);

/** The topics a file's <HelpButton topic=…/> can show: the strings in its topic, a plain one ("mixer") or
    those of an expression ({vocal ? "vocal" : "notes"}). */
function topicsShown(source: string): string[] {
  return [...source.matchAll(/<HelpButton\s+topic=(\{[^}]*\}|"[^"]*")/g)].flatMap((m) => [...m[1].matchAll(/"([^"]+)"/g)].map((s) => s[1]));
}

/** Each panel file with a "?" and the topics it shows. */
const panels = () =>
  sources(ui).flatMap((file) => {
    const shown = topicsShown(readFileSync(file, "utf8"));
    return shown.length ? [{ file: relative(ui, file).replaceAll("\\", "/"), shown }] : [];
  });

test("the reader finds a plain topic and the topics of an expression", () => {
  assert.deepEqual(topicsShown(`<HelpButton topic="mixer" />`), ["mixer"]);
  assert.deepEqual(topicsShown(`<HelpButton topic={vocal ? "vocal" : steps ? "steps" : "notes"} />`), ["vocal", "steps", "notes"]);
  assert.deepEqual(topicsShown(`<Other topic="mixer" /><HelpButtonGroup />`), []);
});

test("every topic has a ? on some panel", () => {
  const shown = new Set(panels().flatMap((p) => p.shown));
  assert.deepEqual(TOPICS.filter((t: string) => !shown.has(t)), [], "topics with a card that no panel's ? opens");
});

test("every ? shows a topic that has a card", () => {
  const known = new Set<string>(TOPICS);
  const unknown = panels().flatMap((p) => p.shown.filter((t) => !known.has(t)).map((t) => `${p.file}: ${t}`));
  assert.deepEqual(unknown, []);
});

test("the panels the cards were made for still have their ?", () => {
  // From the change that added them: the mixer, effects, browser, piano roll (and step grid and Vocal
  // Editor, the same file), Takes editor and audio load window.
  const files = panels().map((p) => p.file).sort();
  for (const file of ["browser/Browser.tsx", "effects/EffectsPanel.tsx", "mixer/Mixer.tsx", "pianoroll/PianoRoll.tsx", "takes/TakesEditor.tsx", "transport/LoadPanel.tsx"])
    assert.ok(files.includes(file), `${file} has no ? any more`);
});
