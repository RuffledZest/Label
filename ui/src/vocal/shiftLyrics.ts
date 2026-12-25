import type { Note } from "../bridge/protocol.ts";
import { MIN_NOTE, type Edited } from "../pianoroll/noteEdits.ts";
import { isBreath } from "./lyricLines.ts";

/** Moving a line's words along its notes, for when one note should have held its syllable (or one
    syllable was too many) and every word after it is on the wrong note. No React here: tests/ui/shiftLyrics.test.ts. */

const EPSILON = 1e-6;
/** A gap of this many beats ends a phrase, as in the Lyric sheet (lyricLines). */
const PHRASE_GAP = 1;

const wordOf = (n: Note) => n.lyric?.trim() ?? "";
/** Holds the syllable before, or has nothing to sing yet. */
const isSpare = (n: Note) => ["", "+", "-", "ー"].includes(wordOf(n));
const isRest = (n: Note) => ["r", "rest"].includes(wordOf(n).toLowerCase()) || isBreath(wordOf(n));

/** The notes whose words move: several selected notes, or from one note to the end of its phrase. */
function line(notes: Note[], selected: Iterable<number>): number[] {
  const inOrder = (a: number, b: number) => notes[a].start - notes[b].start;
  const picked = [...new Set(selected)].filter((i) => notes[i]).sort(inOrder);
  if (picked.length !== 1) return picked;

  const after = notes.map((_, i) => i).filter((i) => i !== picked[0] && notes[i].start > notes[picked[0]].start + EPSILON).sort(inOrder);
  for (const i of after) {
    const last = notes[picked[picked.length - 1]];
    if (isRest(notes[i]) || notes[i].start - (last.start + last.length) >= PHRASE_GAP - EPSILON) break;
    picked.push(i);
  }
  return picked;
}

/** The note with another's word, and the sounds picked for that word. */
function singing(note: Note, from: Note | null): Note {
  const { lyric: _, sounds: __, soundsFor: ___, ...rest } = note;
  if (!from) return { ...rest, lyric: "+" };
  return {
    ...rest,
    ...(from.lyric !== undefined ? { lyric: from.lyric } : {}),
    ...(from.sounds ? { sounds: from.sounds } : {}),
    ...(from.soundsFor !== undefined ? { soundsFor: from.soundsFor } : {}),
  };
}

/** Each word goes to the next note (1) or the one before (-1). Later: the first note holds what's
    before it, and the last word, with no note left, gets the second half of the last note. Earlier:
    the first note's word goes, and the last note holds. Nothing when there's nothing to move. */
export function shiftLyrics(notes: Note[], selected: Iterable<number>, by: 1 | -1): Edited | null {
  const at = line(notes, selected);
  if (at.length < 2 || at.every((i) => isSpare(notes[i]))) return null;

  const out = [...notes];
  at.forEach((i, k) => {
    out[i] = singing(notes[i], notes[at[k - by]] ?? null);
  });

  const last = at[at.length - 1];
  const select = [...at];
  if (by === 1 && !isSpare(notes[last]) && notes[last].length >= 2 * MIN_NOTE) {
    const half = notes[last].length / 2;
    out[last] = { ...out[last], length: half };
    select.push(out.push({ ...singing(notes[last], notes[last]), start: notes[last].start + half, length: half }) - 1);
  }
  return { notes: out, select };
}
