// Checks that the open pull requests merge into main together, not just one at a time: each one
// alone, every pair, and all of them in number order. Branches written side by side often add a
// line at the same place (a command in protocol.ts, a note in ProjectFormat.h): each merges
// cleanly alone, and the second to land conflicts. Run it before calling a PR ready to merge.
//
//   node tools/check-merges.mjs [options] [branch ...]
//
//   branch ...       check these branches or commits instead of the open PRs
//   --base <ref>     what they merge into (default origin/main, fetched first)
//   --drafts         include draft PRs
//
// It also names a branch that shares more than one point with the base (built on two other branches
// that were merged since): git merges it here, but GitHub, which starts from one of them, calls it a
// conflict. Merging the base into the branch settles it.
//
// Nothing is checked out or written to the working tree: git merge-tree merges in memory.
// Exit code: 0 all clean, 1 a conflict, 2 an error.
import { spawnSync } from "node:child_process";

const args = process.argv.slice(2);
const option = (name, fallback) => {
  const at = args.indexOf(name);
  if (at < 0) return fallback;
  const value = args[at + 1];
  if (!value || value.startsWith("--")) fail(`${name} needs a value.`);
  return value;
};
const known = ["--base", "--drafts"];
const branches = args.filter((a, i) => !a.startsWith("--") && args[i - 1] !== "--base");
const unknown = args.filter((a) => a.startsWith("--") && !known.includes(a));
if (unknown.length) fail(`Unknown option ${unknown.join(" ")}. See the top of tools/check-merges.mjs.`);

function fail(message) {
  console.error(message);
  process.exit(2);
}

function run(cmd, cmdArgs, { allowFailure = false } = {}) {
  const r = spawnSync(cmd, cmdArgs, { encoding: "utf8" });
  if (r.error) fail(`${cmd} didn't start: ${r.error.message}`);
  if (r.status !== 0 && !allowFailure) fail(`${cmd} ${cmdArgs.join(" ")} failed:\n${r.stderr || r.stdout}`);
  return r;
}

const git = (...a) => run("git", a).stdout.trim();

// What to check: the given branches, or the open PRs into main.
const baseRef = option("--base", "origin/main");
if (baseRef.startsWith("origin/")) run("git", ["fetch", "--quiet", "origin", baseRef.slice("origin/".length)]);
const base = git("rev-parse", "--verify", `${baseRef}^{commit}`);

let items;
if (branches.length) {
  items = branches.map((b) => ({ name: b, commit: git("rev-parse", "--verify", `${b}^{commit}`) }));
} else {
  const list = JSON.parse(run("gh", ["pr", "list", "--state", "open", "--base", "main", "--limit", "100",
                                     "--json", "number,title,isDraft"]).stdout);
  items = list
    .filter((p) => args.includes("--drafts") || !p.isDraft)
    .sort((a, b) => a.number - b.number)
    .map((p) => {
      // pull/N/head works for branches from forks too, and leaves no branch behind.
      run("git", ["fetch", "--quiet", "origin", `pull/${p.number}/head`]);
      return { name: `#${p.number} ${p.title}`, commit: git("rev-parse", "FETCH_HEAD") };
    });
}

if (items.length === 0) {
  console.log("No open pull requests to check.");
  process.exit(0);
}

/** Merges `head` into `onto` in memory: { commit } when clean, { files } when it conflicts. */
function merge(onto, head) {
  const r = run("git", ["merge-tree", "--write-tree", "--name-only", "--no-messages", onto, head], { allowFailure: true });
  const lines = r.stdout.trim().split("\n").filter(Boolean);
  if (r.status === 1) return { files: lines.slice(1) };
  if (r.status !== 0) fail(`git merge-tree failed:\n${r.stderr}`);
  // A commit of the result, so the next merge can build on it (never on a branch: git gc takes it).
  const commit = run("git", ["commit-tree", lines[0], "-p", onto, "-p", head, "-m", "check-merges"]).stdout.trim();
  return { commit };
}

let conflicts = 0;
const report = (what, result) => {
  if (result.files) {
    ++conflicts;
    console.log(`CONFLICT  ${what}\n          in ${result.files.join(", ")}`);
  }
};

console.log(`Checking ${items.length} against ${baseRef} (${base.slice(0, 9)}):`);
for (const item of items) console.log(`  ${item.name}`);
console.log("");

const alone = new Map();
for (const item of items) {
  const shared = git("merge-base", "--all", base, item.commit).split("\n").filter(Boolean);
  if (shared.length > 1) {
    ++conflicts;
    console.log(`GITHUB    ${item.name}\n          has ${shared.length} merge bases with ${baseRef}: GitHub may call it a conflict. Merge ${baseRef} into it.`);
  }
  const result = merge(base, item.commit);
  alone.set(item, result);
  report(`${item.name} with ${baseRef}`, result);
}

for (let i = 0; i < items.length; ++i)
  for (let j = i + 1; j < items.length; ++j) {
    const first = alone.get(items[i]);
    if (first.files || alone.get(items[j]).files) continue; // already reported against the base
    report(`${items[i].name} and ${items[j].name} (whichever lands second)`, merge(first.commit, items[j].commit));
  }

// All together: a conflict only three or more make shows here.
if (conflicts === 0 && items.length > 2) {
  let onto = base;
  for (const item of items) {
    const result = merge(onto, item.commit);
    if (result.files) {
      report(`all of them, at ${item.name}`, result);
      break;
    }
    onto = result.commit;
  }
}

if (conflicts === 0) {
  console.log(items.length === 1 ? "It merges cleanly." : `All ${items.length} merge cleanly together.`);
  process.exit(0);
}

console.log(`\n${conflicts} problem${conflicts > 1 ? "s" : ""}: for two that conflict, merge one, then merge ${baseRef} into the other before calling it ready.`);
process.exit(1);
