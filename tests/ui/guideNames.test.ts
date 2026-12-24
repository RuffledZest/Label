// The user guide (docs/guide/*.md) names what to click, and links its pages to each other. A
// renamed command or a moved page leaves the guide pointing at something that isn't there, and
// nothing else would notice. Every relative link must lead to a file that exists, every guide page
// must be listed in the guide's index, and every bold command (a name ending in "…", or a part of a
// "A → B…" path that does) must be a t("…") text in ui/src. Files are read as text, as
// effects.test.ts does. Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { join, resolve } from "node:path";

const repo = join(import.meta.dirname, "../..");
const guide = join(repo, "docs/guide");
const ui = join(repo, "ui/src");

const pages = (): string[] => readdirSync(guide).filter((f) => f.endsWith(".md")).sort();
const read = (page: string) => readFileSync(join(guide, page), "utf8");
const uiFiles = (dir: string): string[] =>
  readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
    e.isDirectory() ? uiFiles(join(dir, e.name)) : /\.(ts|tsx)$/.test(e.name) ? [join(dir, e.name)] : []);

// Markdown links [text](target): the targets that are files in the repo (not web addresses or
// anchors on the same page), without any #anchor.
const relativeLinks = (md: string): string[] =>
  [...md.matchAll(/\]\(([^)\s]+)\)/g)].map((m) => m[1])
    .filter((t) => !/^[a-z][a-z0-9+.-]*:/i.test(t) && !t.startsWith("#"))
    .map((t) => t.replace(/#.*$/, ""));

// The commands a page names: each **bold** name, split at "→" into the steps of a menu path, keeping
// the steps that end in "…".
const boldCommands = (md: string): string[] =>
  [...md.matchAll(/\*\*([^*\n]+)\*\*/g)].flatMap((m) => m[1].split("→").map((s) => s.trim()))
    .filter((s) => s.endsWith("…"));

// The texts given to t("…") in the UI, with each {placeholder} written as "…", the way the guide
// writes a name that changes ("Move Into …" for t("Move Into {name}")).
const uiTexts = (source: string): string[] =>
  [...source.matchAll(/\bt\(\s*"((?:[^"\\]|\\.)*)"/g)].map((m) => m[1])
    .map((s) => s.replace(/\{\w+\}/g, "…").replace(/……/g, "…"));

test("every relative link in the guide leads to a file", () => {
  const broken = pages().flatMap((page) =>
    relativeLinks(read(page)).filter((t) => !existsSync(resolve(guide, t))).map((t) => `${page}: ${t}`));
  assert.deepEqual(broken, [], "these links lead nowhere:\n" + broken.join("\n"));
});

test("the guide's index lists every page", () => {
  const listed = new Set(relativeLinks(read("README.md")).map((t) => resolve(guide, t)));
  const left = pages().filter((p) => p !== "README.md" && !listed.has(join(guide, p)));
  assert.deepEqual(left, [], "add these to docs/guide/README.md:\n" + left.join("\n"));
});

test("every command the guide names is a text in the UI", () => {
  const texts = new Set(uiFiles(ui).flatMap((f) => uiTexts(readFileSync(f, "utf8"))));
  const missing = pages().flatMap((page) =>
    boldCommands(read(page)).filter((c) => !texts.has(c)).map((c) => `${page}: ${c}`));
  assert.deepEqual(missing, [], "no t(\"…\") text in ui/src for:\n" + missing.join("\n"));
});

test("the readers pick out links, commands and UI texts", () => {
  assert.deepEqual(relativeLinks("[a](b.md) [c](../d.md#x) [e](https://x.org/f.md) [g](#h) [i](mailto:j)"),
    ["b.md", "../d.md"]);
  assert.deepEqual(boldCommands("**File → Import…**, **Save**, **Audio Settings… → Display**, **Move Into …**"),
    ["Import…", "Audio Settings…", "Move Into …"]);
  assert.deepEqual(uiTexts(`t("Clip Tempo…") t( "Move Into {name}", { name }) t("Terms of {name}…") at("x") t("a \\"b\\"")`),
    ["Clip Tempo…", "Move Into …", "Terms of …", 'a \\"b\\"']);
});
