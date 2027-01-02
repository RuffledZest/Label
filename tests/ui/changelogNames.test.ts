// CHANGELOG.md's "Next release" tells people what to click ("Edit → What's Causing This?…",
// **Install voice from ZIP…**). A command renamed before the release leaves the entry naming something
// that isn't there, as guideNames.test.ts guards for the guide. Here: every command the section names
// (a bold name ending in "…", or a step of an "A → B…" menu path that does) is a t("…") text in ui/src,
// and every relative link in the file leads to a file. Released versions' sections stay as they were
// written and aren't checked. Files are read as text. Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { join, resolve } from "node:path";

const repo = join(import.meta.dirname, "../..");
const changelog = readFileSync(join(repo, "CHANGELOG.md"), "utf8");

const uiFiles = (dir: string): string[] =>
  readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
    e.isDirectory() ? uiFiles(join(dir, e.name)) : /\.(ts|tsx)$/.test(e.name) ? [join(dir, e.name)] : []);

/** The texts given to t("…"), each {placeholder} written as "…" (as guideNames.test.ts reads them). */
const uiTexts = (source: string): string[] =>
  [...source.matchAll(/\bt\(\s*"((?:[^"\\]|\\.)*)"/g)].map((m) => m[1])
    .map((s) => s.replace(/\{\w+\}/g, "…").replace(/……/g, "…"));

/** The part of the file under "## Next release", up to the next "## ". */
const nextRelease = (md: string): string => {
  const at = md.search(/^## Next release/m);
  if (at < 0) return "";
  const rest = md.slice(at + 3);
  const end = rest.search(/^## /m);
  return end < 0 ? rest : rest.slice(0, end);
};

/** Commands named: bold names ending in "…", and steps of menu paths written with "→" (bold or not, across
    line breaks) that end in "…": a step after an arrow up to its "…", or a step that ends in "…" just
    before one, in capitalised words ("Audio Settings… → Display"). A step is a few words with no comma, colon,
    full stop or bracket. */
const commands = (md: string): string[] => {
  const text = md.replace(/\s*\n\s*/g, " ");
  const bold = [...text.matchAll(/\*\*([^*]+)\*\*/g)].flatMap((m) => m[1].split("→").map((s) => s.trim()));
  const after = [...text.matchAll(/→ ([^→,;:.()*]+?…)/g)].map((m) => m[1]);
  const before = [...text.matchAll(/((?:[A-Z][\w'’]* (?:(?:and|of|from|as|to|in) )?)*[A-Z][\w'’]*…) →/g)].map((m) => m[1]);
  const words = (s: string) => s.split(" ").length <= 6;
  return [...new Set([...bold, ...after, ...before].map((s) => s.trim()).filter((s) => s.endsWith("…") && words(s)))];
};

const relativeLinks = (md: string): string[] =>
  [...md.matchAll(/\]\(([^)\s]+)\)/g)].map((m) => m[1])
    .filter((t) => !/^[a-z][a-z0-9+.-]*:/i.test(t) && !t.startsWith("#"))
    .map((t) => t.replace(/#.*$/, ""));

test("the file has a Next release section that names commands", () => {
  assert.ok(nextRelease(changelog).length > 0, "no \"## Next release\" in CHANGELOG.md");
  assert.ok(commands(nextRelease(changelog)).length > 0, "the reader found no commands: has the file's style changed?");
});

test("every command the next release names is a text in the UI", () => {
  const texts = new Set(uiFiles(join(repo, "ui/src")).flatMap((f) => uiTexts(readFileSync(f, "utf8"))));
  const missing = commands(nextRelease(changelog)).filter((c) => !texts.has(c));
  assert.deepEqual(missing, [], "no t(\"…\") text in ui/src for:\n" + missing.join("\n"));
});

test("every relative link in the changelog leads to a file", () => {
  const broken = relativeLinks(changelog).filter((t) => !existsSync(resolve(repo, t)));
  assert.deepEqual(broken, [], "these links lead nowhere:\n" + broken.join("\n"));
});

test("the readers pick out the section, commands and links", () => {
  const md = "# What's new\n\n## Next release (not yet released)\n\n- **Install voice from ZIP…** and Edit → Undo History… (Ctrl+Alt+Z).\n" +
    "- File → Export Song as ZIP…, then **Settings → Editing**. **Rest Now** too. Edit → What's Causing\n  This?… and\n" +
    "  right-click one → Add Harmony…, or open the Audio Settings… → Display, or Pitch and Speed… → Best. A → Display. Then Import… The **More** menu (…). **Add Harmony… explains itself**.\n\n" +
    "## 0.1.0\n\n- **Old Name…**\n";
  assert.deepEqual(commands(nextRelease(md)),
    ["Install voice from ZIP…", "Undo History…", "Export Song as ZIP…", "What's Causing This?…", "Add Harmony…", "Audio Settings…", "Pitch and Speed…"]);
  assert.equal(nextRelease("# x\n## 0.1.0\n- a\n"), "");
  assert.deepEqual(relativeLinks("[a](docs/guide/README.md) [b](https://x.org/c.md) [d](#e) [f](g.md#h)"), ["docs/guide/README.md", "g.md"]);
});
