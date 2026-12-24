// The user guide in the app (ui/src/help/guide.ts), on the real pages in docs/guide.
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { test } from "node:test";
import { guidePages, inlineOf, parseGuidePage, searchGuide, slugOf, type Inline } from "../../ui/src/help/guide.ts";

const folder = new URL("../../docs/guide/", import.meta.url);
const files = Object.fromEntries(readdirSync(folder).filter((f) => f.endsWith(".md")).map((f) => [`../../../docs/guide/${f}`, readFileSync(new URL(f, folder), "utf8")]));
const pages = guidePages(files);

const inlinesOf = (page: (typeof pages)[number]): Inline[] =>
  page.blocks.flatMap((b) =>
    b.kind === "paragraph" ? b.inline
    : b.kind === "list" ? b.items.flatMap((i) => [...i.inline, ...i.items.flat()])
    : b.kind === "table" ? [b.head, ...b.rows].flat(2)
    : [{ kind: "text" as const, text: b.text }]);

test("every page is read whole: no Markdown is left in the text, and no words are lost", () => {
  assert.ok(pages.length >= 9);
  for (const [path, markdown] of Object.entries(files)) {
    const page = pages.find((p) => path.endsWith(`/${p.id}.md`))!;
    const shown = inlinesOf(page);
    for (const part of shown) if (part.kind !== "code") assert.doesNotMatch(part.text, /\*\*|`|\]\(|^#+ |^\||^\s*- |^>|!\[/, `${page.id}: ${part.text}`);
    const words = (s: string) => s.replace(/\]\([^)]*\)/g, " ").match(/[\p{L}\p{N}]+/gu)!;
    const numbers = markdown.match(/^\s*\d+\. /gm)?.length ?? 0; // a numbered list's own numbers
    assert.equal(words(shown.map((p) => p.text).join(" ")).length, words(markdown).length - numbers, page.id);
  }
});

test("its links lead to pages and headings that are there", () => {
  for (const page of pages)
    for (const link of inlinesOf(page))
      if (link.kind === "link" && link.page !== null) {
        const to = link.page ? pages.find((p) => p.id === link.page) : page;
        assert.ok(to, `${page.id}: ${link.href}`);
        if (link.heading) assert.ok(to.blocks.some((b) => b.kind === "heading" && b.slug === link.heading), `${page.id}: ${link.href}`);
      }
});

test("the first page is first, then the others in its order", () => {
  assert.equal(pages[0].id, "README");
  const listed = [...files["../../../docs/guide/README.md"].matchAll(/^- \[[^\]]+\]\(([\w-]+)\.md\)/gm)].map((m) => m[1]);
  assert.deepEqual(pages.slice(1, 1 + listed.length).map((p) => p.id), listed);
});

test("lists, tables and lines that go on", () => {
  const { title, blocks } = parseGuidePage("x", "# T\n\nOne\ntwo **b**.\n\n- a\n  goes on\n  - inside\n- c\n\n1. first\n\n| N | D |\n| --- | --- |\n| 36 | Kick |\n");
  assert.equal(title, "T");
  assert.deepEqual(blocks.map((b) => b.kind), ["heading", "paragraph", "list", "list", "table"]);
  assert.deepEqual(blocks[1], { kind: "paragraph", inline: [{ kind: "text", text: "One two " }, { kind: "strong", text: "b" }, { kind: "text", text: "." }] });
  assert.deepEqual(blocks[2], { kind: "list", ordered: false, items: [{ inline: [{ kind: "text", text: "a goes on" }], items: [[{ kind: "text", text: "inside" }]] }, { inline: [{ kind: "text", text: "c" }], items: [] }] });
  assert.equal(blocks[4].kind === "table" && blocks[4].rows.length, 1);
  assert.equal(slugOf("What's left: Kick & snare"), "whats-left-kick--snare");
  assert.deepEqual(inlineOf("[C](../../CHANGELOG.md)"), [{ kind: "link", text: "C", page: null, heading: "", href: "../../CHANGELOG.md" }]);
});

test("a search finds sections with every word, headings first", () => {
  const hits = searchGuide(pages, "freeze track");
  assert.equal(hits[0].heading, "Freeze a track");
  assert.equal(hits[0].page, "mixing");
  assert.ok(hits.every((h) => h.around.length <= 142));
  assert.deepEqual(searchGuide(pages, "  "), []);
  assert.deepEqual(searchGuide(pages, "zzz freeze"), []);
});
