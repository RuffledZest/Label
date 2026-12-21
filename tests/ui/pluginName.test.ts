// Plugin names in menus (ui/src/settings/pluginName.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { onePerPlugin, pluginMenuName } from "../../ui/src/settings/pluginName.ts";

const plugin = (name: string, format: string, vendor = "Surge Synth Team") => ({ id: `${format}-${name}`, name, vendor, instrument: true, format });

test("a plugin installed once is just its name (and maker)", () => {
  const surge = plugin("Surge XT", "VST3");
  assert.equal(pluginMenuName(surge, [surge]), "Surge XT");
  assert.equal(pluginMenuName(surge, [surge], true), "Surge XT (Surge Synth Team)");
  const nameless = plugin("Thing", "CLAP", "");
  assert.equal(pluginMenuName(nameless, [nameless], true), "Thing (CLAP)");
});

test("the same plugin in two formats says which is which", () => {
  const vst3 = plugin("Surge XT", "VST3");
  const clap = plugin("Surge XT", "CLAP");
  const all = [vst3, clap];
  assert.equal(pluginMenuName(vst3, all), "Surge XT (VST3)");
  assert.equal(pluginMenuName(clap, all), "Surge XT (CLAP)");
  assert.equal(pluginMenuName(clap, all, true), "Surge XT (Surge Synth Team, CLAP)");
});

test("menus list each plugin once, as VST3 when it is installed as VST3 and CLAP", () => {
  const vst3 = plugin("Surge XT", "VST3");
  const clap = plugin("Surge XT", "CLAP");
  const other = plugin("Dexed", "CLAP", "Digital Suburban");
  assert.deepEqual(onePerPlugin([clap, other, vst3]), [other, vst3]);
  assert.deepEqual(onePerPlugin([vst3, clap]), [vst3]);
  // Listed once, it is just its name again.
  assert.equal(pluginMenuName(vst3, onePerPlugin([vst3, clap]), true), "Surge XT (Surge Synth Team)");
});

test("a plugin in only one format, or from two makers with one name, stays listed", () => {
  const clapOnly = plugin("Thing", "CLAP");
  const a = plugin("Reverb", "VST3", "Maker A");
  const b = plugin("Reverb", "VST3", "Maker B");
  assert.deepEqual(onePerPlugin([clapOnly, a, b]), [clapOnly, a, b]);
});

test("a format Label doesn't prefer gives way to VST3 or CLAP, wherever it is in the list", () => {
  const lv2 = plugin("Surge XT", "LV2");
  const clap = plugin("Surge XT", "CLAP");
  assert.deepEqual(onePerPlugin([lv2, clap]), [clap]);
  assert.deepEqual(onePerPlugin([clap, lv2]), [clap]);
  const vst3 = plugin("Surge XT", "VST3");
  assert.deepEqual(onePerPlugin([lv2, vst3]), [vst3]);
  // Installed only in that format, it stays.
  assert.deepEqual(onePerPlugin([lv2]), [lv2]);
});

test("a maker-less plugin in two formats names only its format", () => {
  const vst3 = plugin("Thing", "VST3", "");
  const clap = plugin("Thing", "CLAP", "");
  assert.equal(pluginMenuName(clap, [vst3, clap], true), "Thing (CLAP)");
});
