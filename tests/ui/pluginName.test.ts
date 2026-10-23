// Plugin names in menus (ui/src/settings/pluginName.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { pluginMenuName } from "../../ui/src/settings/pluginName.ts";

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
