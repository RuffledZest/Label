// The voices a vocal clip can sing with (ui/src/vocal/voices.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { colourChoices, knownChoices, songVoices, sungName, voiceChoices } from "../../ui/src/vocal/voices.ts";

const utau = (name: string, error: string | null = null) => ({ kind: "utau" as const, path: `C:/Voices/${name}`, name, error });
const ds = (name: string) => ({
  kind: "diffsinger" as const, path: `C:/Voices/${name}`, name, error: null, notice: null, vocoder: null, lanes: null,
});
const vocalTrack = (voice: ReturnType<typeof utau> | ReturnType<typeof ds> | null, clipVoices: (ReturnType<typeof utau> | ReturnType<typeof ds> | undefined)[]) => ({
  vocal: { voice, phrases: 0, rendered: 0, silent: [], missing: [], expression: 1, language: "ja" as const, view: "", phonemes: {} },
  clips: clipVoices.map((voice, i) => ({
    id: `c${i}`, kind: "midi" as const, name: `Clip ${i}`, start: 0, length: 1, offset: 0, notes: [], ...(voice ? { voice } : {}),
  })),
});

test("the song's voices: every track's and clip's, once each, by name, without ones that can't load", () => {
  const tracks = [
    vocalTrack(utau("Teto"), [undefined, ds("Rei DS")]),
    vocalTrack(utau("Teto"), [utau("Rei")]),
    vocalTrack(utau("Gone", "Not found"), []),
    { clips: [] }, // an audio track
  ];
  assert.deepEqual(songVoices(tracks).map((v) => v.name), ["Rei", "Rei DS", "Teto"]);
});

test("a clip with the track's voice: the track's voice is ticked and isn't listed twice", () => {
  const teto = utau("Teto");
  const choices = voiceChoices({}, teto, [utau("Rei"), teto, ds("Rei DS")]);
  assert.deepEqual(choices.trackVoice, { label: "Track's voice: Teto", checked: true });
  assert.deepEqual(choices.others.map((c) => [c.label, c.checked]), [["Rei", false], ["Rei DS (DiffSinger)", false]]);
});

test("a clip with its own voice: that voice is ticked, not the track's", () => {
  const rei = ds("Rei DS");
  const choices = voiceChoices({ voice: rei }, utau("Teto"), [utau("Teto"), rei]);
  assert.equal(choices.trackVoice.checked, false);
  assert.deepEqual(choices.others.map((c) => [c.label, c.checked]), [["Rei DS (DiffSinger)", true]]);
});

test("a track with no voice yet still offers the song's voices", () => {
  const choices = voiceChoices({}, null, [utau("Teto")]);
  assert.equal(choices.trackVoice.label, "Track's voice");
  assert.equal(choices.others.length, 1);
});

test("voices used before: the one sung now ticked, those listed already left out, twins told apart", () => {
  const known = (path: string, name: string, kind: "utau" | "diffsinger" = "utau") => ({ path, name, kind });
  const list = [known("C:\\Voices\\Teto", "Teto"), known("D:\\Old\\Teto", "Teto"), known("/home/me/Rei", "Rei", "diffsinger"), known("C:\\Voices\\Miko", "Miko")];
  assert.deepEqual(knownChoices(list, "C:\\Voices\\Teto").map((c) => [c.label, c.checked]), [["Teto (Voices)", true], ["Teto (Old)", false], ["Rei (DiffSinger)", false], ["Miko", false]]);
  assert.deepEqual(knownChoices(list, undefined, ["D:\\Old\\Teto", "/home/me/Rei"]).map((c) => c.label), ["Teto", "Miko"]);
});

test("a voice with several colours lists them and shows the one it sings in", () => {
  const rei = { ...ds("Rei DS"), colours: [{ speaker: "embeds/soft", name: "Soft" }, { speaker: "embeds/power", name: "Power" }], colour: "embeds/power" };
  assert.deepEqual(colourChoices(rei), [
    { speaker: "embeds/soft", label: "Colour: Soft", checked: false },
    { speaker: "embeds/power", label: "Colour: Power", checked: true },
  ]);
  assert.equal(sungName(rei), "Rei DS (Power)");
  for (const voice of [ds("Rei DS"), { ...ds("Rei DS"), colours: [], colour: null }, utau("Teto"), null]) {
    assert.deepEqual(colourChoices(voice), []);
    if (voice) assert.equal(sungName(voice), voice.name);
  }
});
