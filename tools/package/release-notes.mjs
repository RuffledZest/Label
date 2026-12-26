// Prints a release's notes: its section of CHANGELOG.md. Refuses when the tag, product.json and the
// changelog don't agree, so a release can't go out under the wrong number or without its notes.
//
//   node tools/package/release-notes.mjs v0.9.0
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

/** The notes for `tag`, or throws saying what to change. */
export function releaseNotes(tag, version, changelog) {
  if (tag !== `v${version}`) throw new Error(`The tag is ${tag}, but product.json says ${version}.`);

  const sections = changelog.replace(/\r/g, "").split(/^## /m).slice(1).map((s) => {
    const end = s.indexOf("\n");
    return { title: s.slice(0, end), text: s.slice(end + 1).trim() };
  });
  if (sections.some((s) => /^next release/i.test(s.title) && s.text))
    throw new Error(`CHANGELOG.md still has entries under "Next release": move them under ${version}.`);

  const own = sections.find((s) => s.title === version || s.title.startsWith(`${version}:`));
  if (!own?.text) throw new Error(`CHANGELOG.md has no section "## ${version}".`);
  return own.text;
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..");
  const read = (file) => fs.readFileSync(path.join(repo, file), "utf8");
  try {
    console.log(releaseNotes(process.argv[2] ?? "", JSON.parse(read("product.json")).version, read("CHANGELOG.md")));
  } catch (e) {
    console.error(e.message);
    process.exit(1);
  }
}
