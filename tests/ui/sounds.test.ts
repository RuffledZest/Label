// The Sounds lane's edits and the sound picker's list (ui/src/vocal/sounds.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { editsOf, isAutomatic, MAX_OFFSET_MS, rankSounds, spellingOf, unknownPhonemes, withSoundEdit, withSpelling, withoutSoundEdits, wordStart } from "../../ui/src/vocal/sounds.ts";

const note = { pitch: 60, start: 0, length: 1, velocity: 100, lyric: "か" };

test("an edit is kept with the lyric it was made for", () => {
  const edited = withSoundEdit(note, 0, { sound: "a か" });
  assert.deepEqual(edited.sounds, [{ sound: "a か" }]);
  assert.equal(edited.soundsFor, "か");
  assert.deepEqual(editsOf(edited), [{ sound: "a か" }]);

  // Another lyric: the old edits no longer apply.
  assert.deepEqual(editsOf({ ...edited, lyric: "さ" }), []);
  // And editing that note starts again from automatic.
  assert.deepEqual(withSoundEdit({ ...edited, lyric: "さ" }, 0, { lead: 10 }).sounds, [{ lead: 10 }]);
});

test("parts merge, and a part set back to nothing is automatic again", () => {
  let n = withSoundEdit(note, 0, { sound: "か", lead: 12.34 });
  n = withSoundEdit(n, 0, { overlap: -8 });
  assert.deepEqual(n.sounds, [{ sound: "か", lead: 12.3, overlap: -8 }]);

  n = withSoundEdit(n, 0, { sound: "", lead: 0 });
  assert.deepEqual(n.sounds, [{ overlap: -8 }]);

  n = withSoundEdit(n, 0, null);
  assert.equal(n.sounds, undefined);
  assert.equal(n.soundsFor, undefined);
  assert.deepEqual(n, note);
});

test("a later sound's edit keeps earlier sounds automatic, and trailing automatic sounds are dropped", () => {
  const word = { ...note, lyric: "sweet" };
  let n = withSoundEdit(word, 2, { lead: 20 });
  assert.deepEqual(n.sounds, [{}, {}, { lead: 20 }]);
  n = withSoundEdit(n, 0, { sound: "す" });
  assert.deepEqual(n.sounds, [{ sound: "す" }, {}, { lead: 20 }]);
  n = withSoundEdit(n, 2, null);
  assert.deepEqual(n.sounds, [{ sound: "す" }]);
});

test("offsets stay within two seconds", () => {
  assert.deepEqual(withSoundEdit(note, 0, { lead: 99999, overlap: -99999 }).sounds, [{ lead: 2000, overlap: -2000 }]);
  assert.equal(MAX_OFFSET_MS, 2000); // the engine clamps to the same (maxSoundOffsetMs in engine/vocal/core/VocalNotes.h)
});

test("a sound is shown as edited only when one of its parts changes something", () => {
  assert.equal(isAutomatic(undefined), true); // a sound with no edit entry
  assert.equal(isAutomatic({}), true);
  assert.equal(isAutomatic({ sound: "", lead: 0, overlap: 0 }), true);
  assert.equal(isAutomatic({ sound: "か" }), false);
  assert.equal(isAutomatic({ lead: -12.5 }), false);
  assert.equal(isAutomatic({ overlap: 30 }), false);
});

test("withoutSoundEdits leaves the rest of the note alone", () => {
  const edited = { ...withSoundEdit(note, 0, { lead: 5 }), glide: 0.1 };
  assert.deepEqual(withoutSoundEdits(edited), { ...note, glide: 0.1 });
});

test("the picker lists the closest sounds first", () => {
  const bank = ["あ", "- か", "a か", "か", "かC5", "i か", "さ", "a さ", "ka"];
  assert.deepEqual(rankSounds(bank, "", "a か", "ka").slice(0, 5), ["a か", "- か", "か", "i か", "かC5"]);
  // The typed lyric comes next ("ka" itself), then the rest in the voice's order.
  assert.deepEqual(rankSounds(bank, "", "a か", "ka").slice(5), ["ka", "あ", "さ", "a さ"]);
  // A search filters, case-insensitively.
  assert.deepEqual(rankSounds(bank, "A ", "a か", "ka"), ["a か", "a さ"]);
  assert.deepEqual(rankSounds(bank, "KA", "", ""), ["ka"]);
  assert.equal(rankSounds(bank, "", "", "", 3).length, 3);
});

// ---- DiffSinger words ----------------------------------------------------------------------

const blind = [
  { pitch: 60, start: 0, length: 1, velocity: 100, lyric: "blind" },
  { pitch: 62, start: 1, length: 1, velocity: 100, lyric: "+" },
  { pitch: 64, start: 2, length: 1, velocity: 100, lyric: "love" },
];

test("a word starts on its lyric's note; '+' notes continue it", () => {
  assert.equal(wordStart(blind, 0), 0);
  assert.equal(wordStart(blind, 1), 0);
  assert.equal(wordStart(blind, 2), 2);
  // Out of order in the list: time order counts.
  assert.equal(wordStart([blind[2], blind[1], blind[0]], 1), 2);
});

test("a word's spelling is its phonemes in time order, wherever they're shown", () => {
  // "n d" of "blind" are shown under "love" (DiffSinger times them before its vowel).
  const sounds = [
    { alias: "b", begin: -0.1, word: 0 },
    { alias: "l", begin: -0.05, word: 0 },
    { alias: "ay", begin: 0, word: 0 },
    { alias: "l", begin: 1.9, word: 2 },
    { alias: "n", begin: 1.8, word: 0 },
    { alias: "d", begin: 1.85, word: 0 },
    { alias: "ah", begin: 2, word: 2 },
  ];
  assert.equal(spellingOf(sounds, 0), "b l ay n d");
  assert.equal(spellingOf(sounds, 2), "l ah");
  assert.equal(spellingOf(sounds, 1), "");
});

test("only phonemes the voice has are accepted", () => {
  assert.deepEqual(unknownPhonemes(" b  l ay  ", ["b", "l", "ay"]), []);
  assert.deepEqual(unknownPhonemes("b lx ay lx", ["b", "l", "ay"]), ["lx"]);
});

test("spelling a word sets it on the word's first note and resets moved phonemes of the word", () => {
  let notes = blind.map((n) => ({ ...n }));
  notes[1] = withSoundEdit(notes[1], 0, { lead: 30 });
  notes[2] = withSoundEdit(notes[2], 0, { lead: 10 });
  const spelled = withSpelling(notes, 0, "  b l  aa n d ");
  assert.deepEqual(spelled[0].sounds, [{ sound: "b l aa n d" }]);
  assert.equal(spelled[0].soundsFor, "blind");
  assert.equal(spelled[1].sounds, undefined); // its moved phoneme was the word's
  assert.deepEqual(spelled[2].sounds, [{ lead: 10 }]); // another word: untouched
  // Back to the voice's own spelling.
  assert.equal(withSpelling(spelled, 0, "")[0].sounds, undefined);
});

test("a note with no lyric keeps edits made for no lyric", () => {
  const { lyric: _l, ...bare } = note;
  const edited = withSoundEdit(bare, 0, { sound: "a" });
  assert.equal(edited.soundsFor, "");
  assert.deepEqual(editsOf(edited), [{ sound: "a" }]);
  // Edits saved with no soundsFor belong to an empty lyric, not to "か".
  assert.deepEqual(editsOf({ ...bare, sounds: [{ sound: "a" }] }), [{ sound: "a" }]);
  assert.deepEqual(editsOf({ ...note, sounds: [{ sound: "a" }] }), []);
});

test("a note with no lyric starts a word of its own; null spelling is the voice's own", () => {
  const notes = [
    { pitch: 60, start: 0, length: 1, velocity: 100, lyric: "blind" },
    { pitch: 60, start: 1, length: 1, velocity: 100 },
    { pitch: 60, start: 2, length: 1, velocity: 100, lyric: "+" },
  ];
  assert.equal(wordStart(notes, 1), 1);
  assert.equal(wordStart(notes, 2), 1);
  const spelled = withSpelling(notes, 0, "b l ay n d");
  assert.deepEqual(spelled[0].sounds, [{ sound: "b l ay n d" }]);
  assert.equal(withSpelling(spelled, 0, null)[0].sounds, undefined);
});
