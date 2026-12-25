// The song's bars inside a clip's note editor. Notes are kept in beats from the clip's content
// start (arrange/time.ts clipBeats), but bars belong to the song: a clip can start partway
// through a bar, and the time signature can change along the song (arranging step 2), so the
// editor's bar lines are the song's, moved to the clip's beats.

import { barAt, beatOfBar, type Grid } from "../arrange/time.ts";

/** A bar line in the editor: `beat` in the clip's beats, `bar` the song's bar number (1-based). */
export type EditorBar = { beat: number; bar: number };

/**
 * The song's bar lines from the clip's beat 0 to `toBeat` (clip beats), with their song bar
 * numbers. `firstBeat` is the song beat where the clip's content starts. A bar line before the
 * content start is left out; the first one shown is the first at or after it.
 */
export function editorBars(g: Grid, firstBeat: number, toBeat: number): EditorBar[] {
  const out: EditorBar[] = [];
  const start = Math.max(0, firstBeat);
  const here = barAt(g, start);
  let bar = here.beatInBar < 1e-6 ? here.bar : here.bar + 1;
  // Content that starts before the song does (a negative first beat) still shows bar 1 at beat 0.
  for (; out.length < 20000; bar++) {
    const beat = beatOfBar(g, bar) - firstBeat;
    if (beat > toBeat + 1e-9) break;
    out.push({ beat, bar });
  }
  return out;
}

/** The start of the song bar that clip beat `beat` falls in, in clip beats. Beats before the song count
    from its start. */
export function barStartAt(g: Grid, firstBeat: number, beat: number): number {
  const song = firstBeat + beat;
  return song < 1e-6 ? -firstBeat : beatOfBar(g, barAt(g, song + 1e-6).bar) - firstBeat;
}

/** The end of the song bar that clip beat `beat` falls in (a bar line, in clip beats); a beat on
    a bar line is its own end. For growing a clip to the end of a bar. */
export function barEndAfter(g: Grid, firstBeat: number, beat: number): number {
  const song = firstBeat + beat;
  if (song <= 0) return -firstBeat;
  const here = barAt(g, song);
  if (here.beatInBar < 1e-6) return beatOfBar(g, here.bar) - firstBeat;
  return beatOfBar(g, here.bar + 1) - firstBeat;
}
