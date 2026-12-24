// The interface's languages (ui/src/i18n). Run: node --test tests/ui
import "./hooks/ts-resolve.ts";
import { MENU_COMMANDS } from "../../ui/src/keys/menuCommands.ts";
import { afterEach, test } from "node:test";
import { readFileSync } from "node:fs";
import assert from "node:assert/strict";
import { allTexts, textsIn } from "./i18nTexts.ts";

const { pieces, setLanguage, t } = await import("../../ui/src/i18n/i18n.ts");
const { ja } = await import("../../ui/src/i18n/ja/index.ts");
const { dawProjectLeftOut } = await import("../../ui/src/state/dawProject.ts");
const { isComposing } = await import("../../ui/src/i18n/composing.ts");
const { window: windowTexts } = await import("../../ui/src/i18n/ja/window.ts");
const { editors } = await import("../../ui/src/i18n/ja/editors.ts");
const { timeline } = await import("../../ui/src/i18n/ja/timeline.ts");
const { SCALE_KINDS } = await import("../../ui/src/pitch/pitch.ts");
const { TEMPO_MULTIPLES } = await import("../../ui/src/arrange/tempoMultiples.ts");
const { mixer } = await import("../../ui/src/i18n/ja/mixer.ts");
const { settings } = await import("../../ui/src/i18n/ja/settings.ts");
const { shortcuts } = await import("../../ui/src/i18n/ja/shortcuts.ts");
const { keyCommands } = await import("../../ui/src/keys/keymap.ts");
const { isGesture, placeShortcuts } = await import("../../ui/src/help/shortcuts.ts");
const { MAIN_LANES, NAMED } = await import("../../ui/src/pianoroll/controllers.ts");
const { DRIVERS, systemWords } = await import("../../ui/src/settings/system.ts");
const { dialogs } = await import("../../ui/src/i18n/ja/dialogs.ts");
const { TARGETS } = await import("../../ui/src/settings/loudness.ts");
const synth = await import("../../ui/src/synth/choices.ts");
const { KNOBS, EQ_BANDS, DELAY_NOTES, FILTER_KINDS } = await import("../../ui/src/effects/panels/knobs.ts");
const arp = await import("../../ui/src/arp/choices.ts");
const { TRACK_COLOURS } = await import("../../ui/src/arrange/trackOrder.ts");

const lists = { ja };
/** The headings of Label's instrument library: { "id", "Name", "Group" } in the engine's list. */
const instrumentGroups = [...readFileSync(new URL("../../engine/daw/Instruments.cpp", import.meta.url), "utf8").matchAll(/\{ "[\w-]+", "[^"]+", "([^"]+)" \}/g)].map((m) => m[1]);
assert.ok(instrumentGroups.includes("Keys") && instrumentGroups.length >= 20, "the engine's list of instruments wasn't found");
/** The presets that come with Label's effects: { "Name", { { parameter, value }… } }. */
const builtInPresets = [...readFileSync(new URL("../../engine/daw/BuiltInPresets.cpp", import.meta.url), "utf8").matchAll(/^ {16}\{ "([^"]+)", \{ \{/gm)].map((m) => m[1]);
assert.ok(builtInPresets.includes("Punchy drums") && builtInPresets.length >= 50, "the engine's list of presets wasn't found");
/** Texts that reach t() from a list or a variable, so the source has no t("…") to find them by. */
const fromLists = new Set([...TRACK_COLOURS.map((c) => c.name),
  ...keyCommands.flatMap((c) => [c.group, c.label]), "No key",
  ...placeShortcuts.flatMap((g) => [g.title, ...g.items.flatMap((s) => (isGesture(s.keys) ? [s.keys, s.what] : [s.what]))]),
  ...Object.values(DRIVERS).flatMap((d) => [d.label, d.note]),
  ...(["windows", "mac", "linux"] as const).flatMap((d) => Object.values(systemWords(d))),
  ...MENU_COMMANDS.map((c) => c.label), ...SCALE_KINDS.map((k) => k.name), ...TEMPO_MULTIPLES.map((m) => m.name),
  ...TARGETS.flatMap((x) => [x.label, x.where]),
  ...Object.values(KNOBS).flatMap((k) => k.map((s) => s.name)), ...EQ_BANDS.map((b) => b.name), ...DELAY_NOTES, ...FILTER_KINDS, "Frequency", "Gain", "Q",
  ...arp.ORDERS.map((o) => o.name), ...arp.RATES,
  ...synth.WAVES.map((w) => w.name), ...synth.FILTERS, ...synth.DELAYS.map((d) => d.name), ...synth.MODES.flatMap((m) => [m.name, m.what]),
  ...instrumentGroups, ...builtInPresets,
  // The engine's own templates (engine/daw/Templates.cpp) and the automation modes.
  "Demo song", "A short finished piece made with Label's own sounds, to play and take apart",
  "Song", "A vocal with keys, bass and a pad", "Vocal only", "One vocal track", "Instrumental", "Keys, bass, lead and pad",
  "Read", "Touch", "Latch", "Write", "Plays the curves", "Writes while you hold a control during playback", "Writes from the first touch until playback stops", "Writes from the start of playback (then Latch)",
  ...Object.values(dawProjectLeftOut),
  "Linear", "Convex (fast)", "Concave (slow)", "S-curve",
  "Quieter", "Louder", "Younger", "Deeper", "Soft", "Pressed", "Clean", "Breathy",
  ...MAIN_LANES.map((l) => l.name), ...Object.values(NAMED),
  "Volume", "Gender", "Tension", "Breath", "Vibrato depth", "Vibrato rate", "Vibrato delay", "Glide in",
  "has terms of use: read them before you share music made with it.", "has no terms file of its own.", "Its vocoder's licence limits commercial use.",
  "Track: audio", "Track: instrument", "Track: drums", "Track: vocal", "Track: bus",
  "Off (as played)", "1/4 notes", "1/8 notes", "1/8 triplets", "1/16 notes", "1/32 notes",
  "Files", "Instruments", "Effects", "Other", "Audio", "MIDI", "Editing", "Shortcuts", "Display"]);
const slots = (text: string) => [...text.matchAll(/\{\w+\}/g)].map((m) => m[0]).sort();

afterEach(() => setLanguage("en"));

test("finding the texts: literals, choices and slots, but not values or other calls", () => {
  assert.deepEqual(textsIn('t("Save"); x = t(on ? "On ({key})" : "Off", { key: key("save") }); at("no"); a.t("no"); pieces("{K} plays"); t(label)'), ["Save", "On ({key})", "Off", "{K} plays"]);
  assert.deepEqual(textsIn('t("the song\'s \\"end\\"")'), ["the song's \"end\""]);
});

for (const [language, list] of Object.entries(lists)) {
  test(`${language}: every text passed to t() is translated, with the same slots`, () => {
    const texts = [...allTexts(), ...fromLists];
    assert.ok(texts.length > 200, `only ${texts.length} texts found: is the search broken?`);
    assert.deepEqual(texts.filter((x) => !list[x]), []);
    assert.deepEqual(Object.entries(list).filter(([en, other]) => String(slots(en)) !== String(slots(other))).map(([en]) => en), []);
  });

  test(`${language}: no translation is left over from a text that is gone`, () => {
    const texts = allTexts();
    assert.deepEqual(Object.keys(list).filter((x) => !texts.has(x) && !fromLists.has(x)), []);
  });
}

test("ja: a text is in one file only, so no two of them can disagree", () => {
  const all = [windowTexts, mixer, editors, timeline, settings, shortcuts, dialogs].flatMap(Object.keys);
  assert.deepEqual(all.filter((x, i) => all.indexOf(x) !== i), []);
});

test("a text in the chosen language, its values put in; English where there is none", () => {
  assert.equal(t("Undo {name}", { name: "Move Clip" }), "Undo Move Clip");
  setLanguage("ja");
  assert.equal(t("Undo {name}", { name: "Move Clip" }), "元に戻す: Move Clip");
  assert.equal(t("Not translated {n}", { n: 0 }), "Not translated 0");
  assert.equal(t("Added {name} to {track}.", { name: "{track}", track: "Bass" }), "Bassに{track}を追加しました。"); // a value isn't read for slots
});

test("a text with elements in it comes in pieces, in the language's order", () => {
  assert.deepEqual(pieces("{K} turns {L}"), [{ slot: "K" }, " turns ", { slot: "L" }]);
});

test("keys pressed while an input method chooses characters are its own", () => {
  assert.ok(isComposing({ isComposing: true, keyCode: 13 }));
  assert.ok(isComposing({ isComposing: false, keyCode: 229 })); // the Enter that ends one, on macOS
  assert.ok(!isComposing({ isComposing: false, keyCode: 13 }));
});
