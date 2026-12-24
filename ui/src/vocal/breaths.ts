import type { Note } from "../bridge/protocol.ts";
import type { Edited } from "../pianoroll/noteEdits.ts";
import { isBreath } from "./lyricLines.ts";

/** Breaths before phrases, as notes with the lyric "br". No React here: tests/ui/breaths.test.ts. */

const EPSILON = 1e-6;
/** A breath's length, and the shortest worth hearing (seconds). */
const LONG = 0.4, SHORT = 0.12;
/** A breath is quieter than the singing. */
const VELOCITY = 80;

/** A breath before each selected note that has a rest before it, filling up to 0.4 s of the rest. One
    note alone sung straight after another takes its breath out of that one's end (a third of it at
    most), as a singer would. The breath is at the note's pitch, so the voice doesn't glide into it.
    Nothing when there's no room, or a breath already. */
export function addBreaths(notes: Note[], selected: Iterable<number>, secondsPerBeat: number, regionStart = 0): Edited | null {
  const long = LONG / secondsPerBeat, short = SHORT / secondsPerBeat;
  const out = [...notes];
  const breaths: number[] = [];
  const picked = [...new Set(selected)].filter((i) => notes[i]);

  for (const i of picked) {
    const note = notes[i];
    if (isBreath(note.lyric ?? "")) continue;

    // The note sounding last before this one.
    let before = -1;
    notes.forEach((n, k) => {
      if (k !== i && n.start < note.start - EPSILON && (before < 0 || n.start + n.length > notes[before].start + notes[before].length)) before = k;
    });
    const free = note.start - (before < 0 ? regionStart : Math.max(regionStart, notes[before].start + notes[before].length));

    let length = Math.min(long, free);
    if (length < short - EPSILON) {
      if (picked.length > 1 || before < 0 || isBreath(notes[before].lyric ?? "")) continue;
      const sung = note.start - notes[before].start;
      length = Math.min(long, sung / 3);
      if (length < short - EPSILON) continue;
      out[before] = { ...notes[before], length: sung - length };
    }
    breaths.push(out.push({ pitch: note.pitch, start: note.start - length, length, velocity: VELOCITY, lyric: "br" }) - 1);
  }
  return breaths.length ? { notes: out, select: breaths } : null;
}
