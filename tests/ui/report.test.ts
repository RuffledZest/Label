// Help → Report a Problem… (ui/src/report/report.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { issueUrl, maxUrl, reportText } from "../../ui/src/report/report.ts";

const page = "https://github.com/example/label";

test("a report: the user's words, the computer, and the crash when it's wanted", () => {
  const text = reportText("  It stopped. ", "Label 1\nWindows 11", "Label 1 crashed.\nLabel: here");
  assert.equal(text, "### What happened\n\nIt stopped.\n\n### Computer\n\n```\nLabel 1\nWindows 11\n```\n\n### Last crash\n\n```\nLabel 1 crashed.\nLabel: here\n```");
  assert.ok(!reportText("x", "y", null).includes("Last crash"));
  assert.match(reportText("", "y", null), /please describe/);
});

test("it's in the address, with nothing Label's link check refuses", () => {
  const report = reportText(`It's "gone" & won't 歌う + 100%`, "a\nb", null);
  const { url, fits } = issueUrl(page, report);
  assert.ok(fits);
  assert.ok(url.startsWith(`${page}/issues/new?body=`));
  assert.doesNotMatch(url, /[\s"'<>\\]/);
  assert.equal(new URL(url).searchParams.get("body"), report);
});

test("one too long for an address is pasted instead", () => {
  const { url, fits } = issueUrl(page, "x".repeat(maxUrl));
  assert.equal(fits, false);
  assert.ok(url.length < maxUrl);
  assert.match(new URL(url).searchParams.get("body") ?? "", /Paste the report here/);
});
