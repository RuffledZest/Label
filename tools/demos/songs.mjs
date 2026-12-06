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
