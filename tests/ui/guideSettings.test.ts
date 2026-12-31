// The user guide (docs/guide/*.md) sends people to Settings by a path: "Settings → Editing → Your plugins",
// "Settings… → MIDI → Loop recording", "Settings… → Output". Each step must still be there: the first a tab
// of the Settings window (or a row of the Audio tab, which it opens on), each later one a text that tab
// shows. A renamed tab or row would leave the guide pointing at nothing, and guideNames.test.ts only checks
// names that end in "…". The window is read as text (ui/src/settings/AudioSettings.tsx: its tabs, and the
// components each tab's panel shows), as guideNames.test.ts reads the UI.
// Run: node --experimental-strip-types --test "tests/ui/*.test.ts"
import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { dirname, join } from "node:path";

const repo = join(import.meta.dirname, "../..");
const read = (path: string) => readFileSync(join(repo, path), "utf8");
const settingsFile = "ui/src/settings/AudioSettings.tsx";
const settings = read(settingsFile);

/** The texts a file shows: t("…"), or t imported as text("…"). */
const textsIn = (source: string): Set<string> => new Set([...source.matchAll(/\b(?:t|text)\("((?:[^"\\]|\\.)*)"/g)].map((m) => m[1]));

/** The window's tabs, in order: id and the label it shows. */
const tabs = [...settings.matchAll(/\{ id: "([a-z]+)", label: "([^"]+)" \}/g)].map((m) => ({ id: m[1], label: m[2] }));

/** Components the window imports, by name, and the file each comes from. */
const imports = new Map(
  [...settings.matchAll(/^import \{ ([A-Za-z, ]+) \} from "(\.[^"]+)";$/gm)].flatMap((m) =>
    m[1].split(",").map((name) => [name.trim(), join(dirname(settingsFile), m[2]) + ".tsx"] as const)));

/** What a tab's panel shows: the texts written in it, and those of the components it puts there. */
function panelTexts(id: string): Set<string> {
  const start = settings.indexOf(`id="settings-panel-${id}"`);
  assert.ok(start >= 0, `no panel for the ${id} tab in ${settingsFile}`);
  const next = settings.indexOf('id="settings-panel-', start + 1);
  const panel = settings.slice(start, next < 0 ? undefined : next);
  const texts = textsIn(panel);
  for (const [, name] of panel.matchAll(/<([A-Z][A-Za-z]+)\b/g)) {
    const file = imports.get(name);
    if (file) for (const s of textsIn(read(file))) texts.add(s);
  }
  return texts;
}

const byLabel = new Map(tabs.map((tab) => [tab.label, panelTexts(tab.id)]));
const firstTab = /initialTab = "([a-z]+)"/.exec(settings)?.[1];
const opensOn = tabs.find((tab) => tab.id === firstTab);

type Path = { page: string; steps: string[] };

/** Every Settings path in the guide. Bold ones (**Settings → A → B**) are read whole; a plain one only to
    its first step, since the words after it run on into the sentence. */
function guidePaths(): Path[] {
  const dir = join(repo, "docs/guide");
  const paths: Path[] = [];
  for (const page of readdirSync(dir).filter((f) => f.endsWith(".md")).sort()) {
    const md = readFileSync(join(dir, page), "utf8").replace(/\s*\n\s*/g, " ");
    const bold = [...md.matchAll(/\*\*([^*]+)\*\*/g)];
    for (const [, span] of bold) {
      const m = /^Settings…? → (.+)$/.exec(span.trim());
      if (m) paths.push({ page, steps: m[1].split(" → ").map((s) => s.trim()) });
    }
    const plain = md.replace(/\*\*[^*]+\*\*/g, "");
    for (const [, first] of plain.matchAll(/Settings…? → ([A-Z][A-Za-z]*)/g)) paths.push({ page, steps: [first] });
  }
  return paths;
}

const paths = guidePaths();

test("both sides were read", () => {
  assert.ok(tabs.length >= 5, `only ${tabs.length} tabs found in ${settingsFile}`);
  for (const label of ["Audio", "MIDI", "Editing"]) assert.ok(byLabel.has(label), `no ${label} tab`);
  assert.ok(opensOn, `the tab the window opens on (${firstTab}) is not one of its tabs`);
  for (const [label, texts] of byLabel) assert.ok(texts.size >= 1, `the ${label} tab shows no text`);
  assert.ok(paths.length >= 8, `only ${paths.length} Settings paths found in the guide`);
  assert.ok(paths.some((p) => p.steps.length >= 2), "no path in the guide goes past a tab");
});

test("each path starts at a tab, or at a row of the tab the window opens on", () => {
  const opening = byLabel.get(opensOn!.label)!;
  const wrong = paths.filter((p) => !byLabel.has(p.steps[0]) && !opening.has(p.steps[0]));
  assert.deepEqual(wrong.map((p) => `${p.page}: Settings → ${p.steps.join(" → ")}`), []);
});

test("each later step is a text its tab shows", () => {
  const wrong: string[] = [];
  for (const p of paths) {
    const texts = byLabel.get(p.steps[0]) ?? byLabel.get(opensOn!.label)!;
    for (const step of p.steps.slice(1)) if (!texts.has(step)) wrong.push(`${p.page}: "${step}" in Settings → ${p.steps.join(" → ")}`);
  }
  assert.deepEqual(wrong, []);
});
