// What a panel's "?" says (ui/src/help/topics.ts): each one leads to a heading that is in the guide.
// Run: node --test tests/ui
import "./hooks/ts-resolve.ts";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";

const { TOPICS, briefOf } = await import("../../ui/src/help/topics.ts");
const { parseGuidePage } = await import("../../ui/src/help/guide.ts");

for (const topic of TOPICS)
  test(`${topic}: short, and its place in the guide exists`, () => {
    const brief = briefOf(topic);
    const page = parseGuidePage(brief.page, readFileSync(new URL(`../../docs/guide/${brief.page}.md`, import.meta.url), "utf8"));
    assert.ok(page.blocks.some((b) => b.kind === "heading" && b.slug === brief.slug), `no ${brief.page}#${brief.slug}`);
    // A card, not a page: the guide has the rest.
    assert.ok(brief.parts.length <= 5);
    for (const text of [brief.what, ...brief.parts.map((p) => p[1])]) assert.ok(text.length <= 170, `${text.length}: ${text}`);
  });
