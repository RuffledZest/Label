import type { AudioClipState } from "../bridge/protocol";
import { atOfSource, warpPoints, xOfOwnTime } from "../arrange/warp.ts";

/**
 * The pitch view of an audio clip (time and pitch step 6): the notes and pitch found in its file
 * (the engine's daw/AudioPitch, command clip.pitch) drawn where they play in the clip and at the
 * pitch they sound (the clip's own pitch change added).
 *
 * Times from the engine are seconds in the file; on screen, x is pixels from the clip's start, as
 * the arrange view draws its waveform (warp markers, trim and speed included).
 */

export type FoundNote = { start: number; length: number; pitch: number };
export type FoundPitch = { framePeriod: number; hz: number[]; notes: FoundNote[] };

type Clip = Pick<AudioClipState, "warp" | "sourceLength" | "offset" | "speed" | "pitch">;

const NAMES = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];

/** A MIDI note number with a fraction for a pitch in Hz (69 = A 440 Hz). */
export const midiOf = (hz: number) => 69 + 12 * Math.log2(hz / 440);

/** "A3", or "A3 +12¢" / "C♯4 −8¢" for a pitch between notes (the nearest note and how far off). */
export function pitchName(midi: number) {
  const nearest = Math.round(midi);
  const cents = Math.round((midi - nearest) * 100);
  const name = `${NAMES[((nearest % 12) + 12) % 12]}${Math.floor(nearest / 12) - 1}`;
  return cents === 0 ? name : `${name} ${cents > 0 ? "+" : "−"}${Math.abs(cents)}¢`;
}

/** Pixels from the clip's start where the file's moment `source` plays. */
export function xOfSource(clip: Clip, source: number, pxPerSecond: number) {
  return xOfOwnTime(clip, atOfSource(warpPoints(clip), source), pxPerSecond);
}

/** The found notes as bars on screen: x and width in pixels from the clip's start, at the pitch
 *  they sound. Notes wholly outside the clip's visible part (0 to `width`) are left out; those
 *  across an edge are cut at it. */
export function noteBars(clip: Clip, notes: FoundNote[], pxPerSecond: number, width: number) {
  const bars: { x: number; width: number; pitch: number; note: FoundNote }[] = [];
  for (const note of notes) {
    const from = Math.max(0, xOfSource(clip, note.start, pxPerSecond));
    const to = Math.min(width, xOfSource(clip, note.start + note.length, pxPerSecond));
    if (to > from) bars.push({ x: from, width: to - from, pitch: note.pitch + clip.pitch, note });
  }
  return bars;
}

/** The pitch curve on screen: runs of points (x in pixels from the clip's start, pitch as MIDI),
 *  broken where the sound isn't voiced and at the clip's visible edges. */
export function curveRuns(clip: Clip, found: Pick<FoundPitch, "framePeriod" | "hz">, pxPerSecond: number, width: number) {
  const runs: { x: number; pitch: number }[][] = [];
  let run: { x: number; pitch: number }[] = [];
  const end = () => {
    if (run.length > 1) runs.push(run);
    run = [];
  };
  found.hz.forEach((hz, i) => {
    const x = xOfSource(clip, i * found.framePeriod, pxPerSecond);
    if (!(hz > 0) || x < 0 || x > width) return end();
    run.push({ x, pitch: midiOf(hz) + clip.pitch });
  });
  end();
  return runs;
}

/** The rows to show (lowest and highest MIDI note): every found note and voiced pitch with three
 *  semitones to spare, at least two octaves, centred on what was found; two octaves around A3
 *  when nothing was. */
export function pitchRange(found: Pick<FoundPitch, "hz" | "notes">, transpose = 0): [number, number] {
  let lo = Infinity;
  let hi = -Infinity;
  for (const note of found.notes) {
    lo = Math.min(lo, note.pitch);
    hi = Math.max(hi, note.pitch);
  }
  for (const hz of found.hz)
    if (hz > 0) {
      lo = Math.min(lo, midiOf(hz));
      hi = Math.max(hi, midiOf(hz));
    }
  if (!Number.isFinite(lo)) return [45, 69];
  lo = Math.floor(lo + transpose) - 3;
  hi = Math.ceil(hi + transpose) + 3;
  const short = 24 - (hi - lo);
  if (short > 0) {
    lo -= Math.floor(short / 2);
    hi += Math.ceil(short / 2);
  }
  return [Math.max(0, lo), Math.min(127, hi)];
}

/** The view's zooms, in pixels a second. */
export const ZOOMS = [12, 18, 25, 35, 50, 70, 100, 140, 200, 280, 400, 560, 800];

/** The closest-in zoom (an index into ZOOMS) at which `seconds` fit in `px`; the farthest out if
 *  none does. */
export function fittingZoom(seconds: number, px: number) {
  let best = 0;
  ZOOMS.forEach((z, i) => {
    if (seconds * z <= px) best = i;
  });
  return best;
}
