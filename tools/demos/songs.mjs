// Public-domain melodies with lyrics, shared by the demo scripts (make-demo-songs.mjs sings them in
// Label; make-plugin-midi.mjs writes them as MIDI files for the Label Vocal plugin).
// A note is [MIDI pitch, beats, lyric]; [null, beats] is a rest. "+" holds the previous sound.

// ---- Sakura Sakura: 72 BPM, 4/4, Miyako-bushi scale on A ----------------------------------------
const A4 = 69, B4 = 71, C5 = 72, E4 = 64, F4 = 65, C4 = 60, B3 = 59;
const sakuraLines = [
  [[A4, 1, "さ"], [A4, 1, "く"], [B4, 2, "ら"], [A4, 1, "さ"], [A4, 1, "く"], [B4, 2, "ら"]],
  [[A4, 1, "や"], [B4, 1, "よ"], [C5, 1, "い"], [B4, 1, "の"], [A4, 1, "そ"], [B4, 0.5, "ら"], [A4, 0.5, "+"], [F4, 2, "は"]],
  [[E4, 1, "み"], [C4, 1, "わ"], [E4, 1, "た"], [F4, 1, "す"], [E4, 1, "か"], [E4, 0.5, "ぎ"], [C4, 0.5, "+"], [B3, 2, "り"]],
  [[A4, 1, "か"], [B4, 1, "す"], [C5, 1, "み"], [B4, 1, "か"], [A4, 1, "く"], [B4, 0.5, "も"], [A4, 0.5, "+"], [F4, 2, "か"]],
  [[E4, 1, "に"], [C4, 1, "お"], [E4, 1, "い"], [F4, 1, "ぞ"], [E4, 1, "い"], [E4, 0.5, "ず"], [C4, 0.5, "+"], [B3, 2, "る"]],
  [[A4, 1, "い"], [A4, 1, "ざ"], [B4, 2, "や"], [A4, 1, "い"], [A4, 1, "ざ"], [B4, 2, "や"]],
  [[E4, 1, "み"], [F4, 1, "に"], [B4, 0.5, "ゆ"], [A4, 0.5, "+"], [F4, 1, "か"], [E4, 4, "ん"]],
];
// Each line ends a beat early: room to breathe before the next.
export const sakuraMelody = sakuraLines.flatMap((line) => {
  const last = line[line.length - 1];
  return [...line.slice(0, -1), [last[0], last[1] - 0.5, last[2]], [null, 0.5]];
});
// ---- Amazing Grace: 76 BPM, 3/4, G major, sung in English ---------------------------------------
const D4 = 62, G4 = 67, A4g = 69, B4g = 71, D5 = 74;
export const grace = [
  [null, 5], // an intro bar and two beats; "A-" is the pickup
  [D4, 1, "Amazing"], [G4, 2, "+"], [B4g, 0.5, "+"], [G4, 0.5, "+"], [B4g, 2, "grace"], [A4g, 1, "how"],
  [G4, 2, "sweet"], [E4, 1, "the"], [D4, 2, "sound"], [D4, 1, "that"],
  [G4, 2, "saved"], [B4g, 0.5, "a"], [G4, 0.5, "+"], [B4g, 2, "wretch"], [A4g, 1, "like"],
  [D5, 4, "me"], [null, 1], [B4g, 1, "I"],
  [D5, 2, "once"], [B4g, 0.5, "was"], [D5, 0.5, "+"], [B4g, 2, "lost"], [A4g, 1, "but"],
  [G4, 2, "now"], [E4, 1, "am"], [D4, 2, "found"], [D4, 1, "was"],
  [G4, 2, "blind"], [B4g, 0.5, "but"], [G4, 0.5, "+"], [B4g, 2, "now"], [A4g, 1, "I"],
  [G4, 6, "see"],
];

// ---- More public-domain songs (10 Dec 2026). Notes from the melody transcriptions in Wikipedia's
// articles (LilyPond <score> blocks), converted by hand; melodies and lyrics are traditional or by
// writers who died long ago. -----------------------------------------------------------------------
const NOTE = { C: 0, D: 2, E: 4, F: 5, G: 7, A: 9, B: 11 };
/** "F#4" -> MIDI note number (C4 = 60). */
const p = (name) => {
  const [, letter, accidental, octave] = /^([A-G])([#b]?)(-?\d)$/.exec(name);
  return 12 * (Number(octave) + 1) + NOTE[letter] + (accidental === "#" ? 1 : accidental === "b" ? -1 : 0);
};
/** Notes written as ["D4", beats, lyric] (or [null, beats] for a rest) -> [MIDI pitch, beats, lyric]. */
const notes = (list) => list.map(([name, beats, lyric]) => (name === null ? [null, beats] : [p(name), beats, lyric]));

// Scarborough Fair: traditional English ballad, the version commonly sung today (D Dorian), 3/4,
// sung in English at 120 BPM. Each line's last note gives up half a beat to breathe.
export const scarborough = notes([
  [null, 3], // an intro bar
  ["D4", 2, "Are"], ["D4", 1, "you"], ["A4", 0.5, "going"], ["A4", 1.5, "+"], ["A4", 1, "to"],
  ["E4", 1.5, "Scarborough"], ["F4", 0.5, "+"], ["E4", 1, "+"], ["D4", 2.5, "Fair"], [null, 1.5],
  ["A4", 1, "Parsley"], ["C5", 1, "+"], ["D5", 2, "sage"], ["C5", 1, "rosemary"], ["A4", 1, "+"], ["B4", 1, "+"],
  ["G4", 1, "and"], ["A4", 1.5, "thyme"], [null, 0.5],
  ["D5", 1, "Remember"], ["D5", 2, "+"], ["D5", 1, "+"], ["C5", 2, "me"], ["A4", 1, "to"],
  ["A4", 1, "one"], ["G4", 1, "who"], ["F4", 1, "lives"], ["E4", 2.5, "there"], [null, 0.5],
  ["D4", 2, "she"], ["A4", 1, "once"], ["G4", 2, "was"], ["F4", 1, "a"],
  ["E4", 1, "true"], ["D4", 1, "love"], ["C4", 1, "of"], ["D4", 3, "mine"],
]);

// Auld Lang Syne: Scottish (words by Robert Burns, 1788), F major, 4/4, 80 BPM, verse and chorus.
// "take a cup of kindness" and "my dear", as it is commonly sung in English. A slurred pair of notes
// is one syllable ("auld" over C-A). In the chorus, the second "for" is D5 like the first (the
// Wikipedia score's relative octave mark puts it at D6).
export const auldLangSyne = notes([
  [null, 3], // most of an intro bar; "Should" is the pickup
  ["C4", 1, "Should"],
  ["F4", 1.5, "auld"], ["F4", 0.5, "acquaintance"], ["F4", 1, "+"], ["A4", 1, "+"],
  ["G4", 1.5, "be"], ["F4", 0.5, "forgot"], ["G4", 1, "+"], ["A4", 1, "and"],
  ["F4", 1.5, "never"], ["F4", 0.5, "+"], ["A4", 1, "brought"], ["C5", 1, "to"],
  ["D5", 2.5, "mind"], [null, 0.5], ["D5", 1, "Should"],
  ["C5", 1.5, "auld"], ["A4", 0.5, "acquaintance"], ["A4", 1, "+"], ["F4", 1, "+"],
  ["G4", 1.5, "be"], ["F4", 0.5, "forgot"], ["G4", 1, "+"], ["A4", 1, "and"],
  ["F4", 1.5, "auld"], ["D4", 0.5, "+"], ["D4", 1, "lang"], ["C4", 1, "+"],
  ["F4", 2.5, "syne"], [null, 0.5], ["D5", 1, "For"],
  ["C5", 1.5, "auld"], ["A4", 0.5, "+"], ["A4", 1, "lang"], ["F4", 1, "+"],
  ["G4", 1.5, "syne"], ["F4", 0.5, "my"], ["G4", 1, "dear"], ["D5", 1, "for"],
  ["C5", 1.5, "auld"], ["A4", 0.5, "+"], ["A4", 1, "lang"], ["C5", 1, "+"],
  ["D5", 2.5, "syne"], [null, 0.5], ["D5", 1, "we'll"],
  ["C5", 1.5, "take"], ["A4", 0.5, "a"], ["A4", 1, "cup"], ["F4", 1, "of"],
  ["G4", 1.5, "kindness"], ["F4", 0.5, "+"], ["G4", 1, "yet"], ["A4", 1, "for"],
  ["F4", 1.5, "auld"], ["D4", 0.5, "+"], ["D4", 1, "lang"], ["C4", 1, "+"],
  ["F4", 3, "syne"],
]);

// 故郷 Furusato (1914, words 高野辰之 Takano Tatsuyuki, music 岡野貞一 Okano Teiichi; both died in the
// 1940s), G major, 3/4, 80 BPM. "ー" in the printed lyrics holds the vowel: "+" here.
export const furusato = notes([
  [null, 3],
  ["G4", 1, "う"], ["G4", 1, "さ"], ["G4", 1, "ぎ"], ["A4", 1.5, "お"], ["B4", 0.5, "い"], ["A4", 1, "し"],
  ["B4", 1, "か"], ["B4", 1, "の"], ["C5", 1, "や"], ["D5", 2, "ま"], [null, 1],
  ["C5", 1, "こ"], ["D5", 1, "ぶ"], ["E5", 1, "な"], ["B4", 1.5, "つ"], ["C5", 0.5, "り"], ["B4", 1, "し"],
  ["A4", 1, "か"], ["A4", 1, "の"], ["F#4", 1, "か"], ["G4", 2, "わ"], [null, 1],
  ["A4", 0.5, "ゆ"], ["G4", 0.5, "+"], ["A4", 1, "め"], ["D4", 1, "は"], ["G4", 0.5, "い"], ["A4", 0.5, "+"], ["B4", 1, "ま"], ["B4", 1, "も"],
  ["C5", 0.5, "め"], ["B4", 0.5, "+"], ["C5", 1.5, "ぐ"], ["E5", 0.5, "+"], ["D5", 0.5, "り"], ["C5", 0.5, "+"], ["B4", 1, "て"], [null, 1],
  ["D5", 1, "わ"], ["D5", 1, "す"], ["D5", 1, "れ"], ["G4", 1.5, "が"], ["A4", 0.5, "た"], ["B4", 1, "き"],
  ["C5", 1, "ふ"], ["C5", 1, "る"], ["A4", 1, "さ"], ["G4", 3, "と"],
]);

// 春が来た Haru ga Kita (1910, words 高野辰之, music 岡野貞一), C major, 4/4, 120 BPM.
export const haruGaKita = notes([
  [null, 4],
  ["G4", 1, "は"], ["E4", 0.5, "る"], ["F4", 0.5, "が"], ["G4", 1, "き"], ["A4", 1, "た"],
  ["G4", 1, "は"], ["E4", 0.5, "る"], ["F4", 0.5, "が"], ["G4", 1, "き"], ["C5", 1, "た"],
  ["A4", 1, "ど"], ["G4", 1, "こ"], ["E4", 1.5, "に"], ["C4", 0.5, "き"], ["D4", 3, "た"], [null, 1],
  ["G4", 1, "や"], ["A4", 0.5, "ま"], ["G4", 0.5, "に"], ["E4", 1, "き"], ["G4", 1, "た"],
  ["C5", 1, "さ"], ["D5", 0.5, "と"], ["C5", 0.5, "に"], ["A4", 1, "き"], ["C5", 1, "た"],
  ["G4", 1, "の"], ["E5", 1, "に"], ["D5", 1.5, "も"], ["G4", 0.5, "き"], ["C5", 4, "た"],
]);
