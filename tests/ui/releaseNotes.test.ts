// What a release says (tools/package/release-notes.mjs), and when it is refused.
import assert from "node:assert/strict";
import { test } from "node:test";
import { releaseNotes } from "../../tools/package/release-notes.mjs";

const log = "# What's new\n\n## 1.1.0: spring\n\n- New.\n\n### Fixed\n\n- A bug.\n\n## 1.0.0: first\n\n- All of it.\n";

test("a release's notes are its own section, with what's under its smaller headings", () => {
  assert.equal(releaseNotes("v1.1.0", "1.1.0", log), "- New.\n\n### Fixed\n\n- A bug.");
  assert.equal(releaseNotes("v1.0.0", "1.0.0", log.replaceAll("\n", "\r\n")), "- All of it.");
});

test("refused: another version, no section, or entries still waiting", () => {
  assert.throws(() => releaseNotes("v1.2.0", "1.1.0", log), /product\.json says 1\.1\.0/);
  assert.throws(() => releaseNotes("v1.1", "1.1", log), /no section/);
  assert.throws(() => releaseNotes("v1.1.0", "1.1.0", log.replace("## 1.1.0", "## Next release (not yet released)\n\n- Not out.\n\n## 1.1.0")), /Next release/);
  assert.equal(releaseNotes("v1.0.0", "1.0.0", log.replace("## 1.1.0", "## Next release (not yet released)\n\n## 1.1.0")), "- All of it.");
});
