// A test run leaves the user's settings as it found them (tests/e2e/keepSettings.mjs): an export once
// came out in mono because a suite had chosen it. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";

const { keepSettings } = await import("../e2e/keepSettings.mjs");

function folderWith(files: Record<string, string>) {
  const folder = fs.mkdtempSync(path.join(os.tmpdir(), "label-settings-"));
  for (const [name, text] of Object.entries(files)) fs.writeFileSync(path.join(folder, name), text);
  return folder;
}
const read = (folder: string, name: string) => fs.readFileSync(path.join(folder, name), "utf8");

test("what a run changed is put back, and no copy is left", () => {
  const folder = folderWith({ "Preferences.xml": "stereo", "Settings.xml": "headphones" });
  const putBack = keepSettings(folder);
  fs.writeFileSync(path.join(folder, "Preferences.xml"), "mono");
  fs.rmSync(path.join(folder, "Settings.xml"));
  putBack();
  assert.equal(read(folder, "Preferences.xml"), "stereo");
  assert.equal(read(folder, "Settings.xml"), "headphones");
  assert.deepEqual(fs.readdirSync(folder).sort(), ["Preferences.xml", "Settings.xml"]);
  fs.rmSync(folder, { recursive: true });
});

test("settings a run made where there were none go again", () => {
  const folder = folderWith({});
  const putBack = keepSettings(folder);
  fs.writeFileSync(path.join(folder, "Preferences.xml"), "mono");
  putBack();
  assert.deepEqual(fs.readdirSync(folder), []);
  fs.rmSync(folder, { recursive: true });
});

test("putting back twice doesn't undo what the user changed after the first", () => {
  const folder = folderWith({ "Preferences.xml": "stereo" });
  const putBack = keepSettings(folder);
  putBack();
  fs.writeFileSync(path.join(folder, "Preferences.xml"), "the user's");
  putBack();
  assert.equal(read(folder, "Preferences.xml"), "the user's");
  fs.rmSync(folder, { recursive: true });
});

test("a run ended by force: its copy is kept aside, and the user's later changes stay", () => {
  const folder = folderWith({ "Preferences.xml": "before the first run" });
  keepSettings(folder); // never put back
  fs.writeFileSync(path.join(folder, "Preferences.xml"), "changed since");
  const said: string[] = [];
  const putBack = keepSettings(folder, (line: string) => said.push(line));
  putBack();
  assert.equal(read(folder, "Preferences.xml"), "changed since");
  const aside = fs.readdirSync(folder).filter((n) => n !== "Preferences.xml");
  assert.equal(aside.length, 1);
  assert.equal(read(path.join(folder, aside[0]), "Preferences.xml"), "before the first run");
  assert.ok(said.length === 1 && said[0].includes(aside[0]));
  fs.rmSync(folder, { recursive: true });
});

test("the test runner keeps the settings before it starts Label", () => {
  const runner = fs.readFileSync(path.join(import.meta.dirname, "../e2e/run-all.mjs"), "utf8");
  const keeps = runner.indexOf("= keepSettings(");
  assert.ok(keeps > 0 && keeps < runner.indexOf("await launch();"));
});
