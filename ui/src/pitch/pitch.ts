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

/** A pitch edit: the recording from `start` to `end` (seconds) moved `semitones`, its drift
 *  flattened by `drift` (0-1; absent = none) (the engine's daw/PitchEdits; the same arrays in the
 *  clip's state and commands). */
export type PitchEdit = [start: number, end: number, semitones: number, drift?: number];

/** A shift fades in and out over this long, centred on its ends (the engine's rampSeconds). */
export const RAMP_SECONDS = 0.02;

/** The shift (semitones) the edits give the recording at `seconds`, ramps included. */
export function shiftAt(edits: PitchEdit[], seconds: number) {
  let total = 0;
  for (const [start, end, semitones] of edits) {
    const fadeIn = Math.min(1, Math.max(0, (seconds - (start - RAMP_SECONDS / 2)) / RAMP_SECONDS));
    const fadeOut = Math.min(1, Math.max(0, (end + RAMP_SECONDS / 2 - seconds) / RAMP_SECONDS));
    total += semitones * Math.min(fadeIn, fadeOut);
  }
  return total;
}

/** Drift is the pitch averaged over this long (seconds), twice over (the engine's driftWindow):
 *  vibrato stays, a slow wander is flattened. */
export const DRIFT_WINDOW = 0.2;
/** Only pitch within this far (semitones) of a stretch's centre counts as its drift (the
 *  engine's driftReach): a tracker's octave slip or a scoop is left out of the average. */
export const DRIFT_REACH = 1;

/** Sums over `half` frames either side of each frame (a running box). */
function boxed(x: Float64Array, half: number) {
  const total = new Float64Array(x.length + 1);
  for (let i = 0; i < x.length; i++) total[i + 1] = total[i] + x[i];
  return x.map((_, i) => total[Math.min(x.length, i + half + 1)] - total[Math.max(0, i - half)]);
}

const median = (values: number[]) => {
  if (!values.length) return NaN;
  const sorted = [...values].sort((a, b) => a - b);
  const m = sorted.length >> 1;
  return sorted.length % 2 ? sorted[m] : (sorted[m - 1] + sorted[m]) / 2;
};

/** What flattening adds (semitones) at each frame of the pitch curve: in each edit with some
 *  drift, the pitch averaged over DRIFT_WINDOW is pulled toward the stretch's centre (the median
 *  of its middle) by its drift, with the shift's ramps. As the engine's pitchrender::driftFix,
 *  so the curve drawn is the one the corrected audio has. */
export function driftFix(edits: PitchEdit[], hz: number[], framePeriod: number) {
  const fix = new Float64Array(hz.length);
  const half = Math.round(DRIFT_WINDOW / framePeriod / 2);
  const full = (2 * half + 1) ** 2; // the weight of a window all voiced
  for (const [start, end, , drift = 0] of edits) {
    if (!(drift > 0)) continue;
    const from = Math.max(0, Math.round(start / framePeriod));
    const to = Math.min(hz.length, Math.round(end / framePeriod));
    if (to <= from) continue;
    const voiced = (a: number, b: number) => hz.slice(a, b).filter((f) => f > 0).map(midiOf);
    const trim = Math.floor((to - from) / 5);
    let centre = median(voiced(from + trim, to - trim));
    if (Number.isNaN(centre)) centre = median(voiced(from, to));
    if (Number.isNaN(centre)) continue;
    const pitch = new Float64Array(to - from);
    const weight = new Float64Array(to - from);
    for (let i = from; i < to; i++)
      if (hz[i] > 0 && Math.abs(midiOf(hz[i]) - centre) <= DRIFT_REACH) {
        pitch[i - from] = midiOf(hz[i]);
        weight[i - from] = 1;
      }
    const sums = boxed(boxed(pitch, half), half);
    const weights = boxed(boxed(weight, half), half);
    // Over the stretch and its ramps (rampSeconds / 2 past either end), the ends' values held.
    const first = Math.max(0, Math.ceil((start - RAMP_SECONDS / 2) / framePeriod - 1e-9));
    const last = Math.min(hz.length - 1, Math.floor((end + RAMP_SECONDS / 2) / framePeriod + 1e-9));
    for (let i = first; i <= last; i++) {
      const k = Math.min(to - 1, Math.max(from, i)) - from;
      const w = weights[k];
      if (!(w > 0)) continue;
      const seconds = i * framePeriod;
      const fadeIn = Math.min(1, Math.max(0, (seconds - (start - RAMP_SECONDS / 2)) / RAMP_SECONDS));
      const fadeOut = Math.min(1, Math.max(0, (end + RAMP_SECONDS / 2 - seconds) / RAMP_SECONDS));
      // Less than a quarter of the window with pitch to go on: the fix fades with it.
      const sure = Math.min(1, w / (0.25 * full));
      const amount = Math.max(-DRIFT_REACH, Math.min(DRIFT_REACH, -(sums[k] / w - centre) * Math.min(drift, 1))) * sure;
      fix[i] += amount * Math.min(fadeIn, fadeOut);
    }
  }
  return fix;
}

/** The edit over exactly a note's stretch (that note's edit). */
const editOf = (n: FoundNote, edits: PitchEdit[]) =>
  edits.find(([start, end]) => Math.abs(start - n.start) < 1e-6 && Math.abs(end - (n.start + n.length)) < 1e-6);

/** Each found note's shift from the edits (an edit over exactly a note's stretch is that note's). */
export function shiftsOf(notes: FoundNote[], edits: PitchEdit[]) {
  return notes.map((n) => editOf(n, edits)?.[2] ?? 0);
}

/** Each found note's drift flattening (0-1) from the edits. */
export function driftsOf(notes: FoundNote[], edits: PitchEdit[]) {
  return notes.map((n) => editOf(n, edits)?.[3] ?? 0);
}

/** The edits for notes moved by `shifts` and flattened by `drifts` (one each per note; 0: not
 *  moved, not flattened), in order. `others`: edits that aren't over a found note (made by the
 *  assistant, say) are kept, unless a note's edit now overlaps them. */
export function editsFor(notes: FoundNote[], shifts: number[], others: PitchEdit[] = [], drifts: number[] = []): PitchEdit[] {
  const forNotes = notes
    .map((n, i): PitchEdit => {
      const drift = drifts[i] ?? 0;
      return drift > 0 ? [n.start, n.start + n.length, shifts[i] ?? 0, drift] : [n.start, n.start + n.length, shifts[i] ?? 0];
    })
    .filter(([, , semitones, drift]) => semitones !== 0 || (drift ?? 0) > 0);
  const kept = others.filter(
    ([start, end]) =>
      !notes.some((n) => Math.abs(start - n.start) < 1e-6 && Math.abs(end - (n.start + n.length)) < 1e-6) &&
      !forNotes.some(([s, e]) => start < e && s < end),
  );
  return [...forNotes, ...kept].sort((a, b) => a[0] - b[0]);
}

/** The shift that puts a note sounding at `pitch` (with `shift` already) on the nearest semitone. */
export const snapped = (pitch: number) => Math.round(pitch) - pitch;

/** A note dragged `rows` semitone rows from where it sounds: its new shift, landing on a whole
 *  semitone (or `free`: by as far as dragged, to the cent). `heard` = its found pitch plus the
 *  clip's pitch change; `shift` = its edit now. */
export function draggedShift(heard: number, shift: number, rows: number, free: boolean) {
  const target = heard + shift + rows;
  const next = free ? Math.round(target * 100) / 100 - heard : Math.round(target) - heard;
  return Math.max(-24, Math.min(24, Math.round(next * 1000) / 1000));
}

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
 *  they sound (their shift, one per note, included). Notes wholly outside the clip's visible part (0 to `width`) are left out; those
 *  across an edge are cut at it. */
export function noteBars(clip: Clip, notes: FoundNote[], pxPerSecond: number, width: number, shifts: number[] = []) {
  const bars: { x: number; width: number; pitch: number; shift: number; index: number; note: FoundNote }[] = [];
  notes.forEach((note, index) => {
    const from = Math.max(0, xOfSource(clip, note.start, pxPerSecond));
    const to = Math.min(width, xOfSource(clip, note.start + note.length, pxPerSecond));
    const shift = shifts[index] ?? 0;
    if (to > from) bars.push({ x: from, width: to - from, pitch: note.pitch + clip.pitch + shift, shift, index, note });
  });
  return bars;
}

/** The pitch curve on screen as it sounds with the edits: runs of points (x in pixels from the
 *  clip's start, pitch as MIDI), broken where the sound isn't voiced and at the clip's visible edges. */
export function curveRuns(clip: Clip, found: Pick<FoundPitch, "framePeriod" | "hz">, pxPerSecond: number, width: number, edits: PitchEdit[] = []) {
  const runs: { x: number; pitch: number }[][] = [];
  const fix = driftFix(edits, found.hz, found.framePeriod);
  let run: { x: number; pitch: number }[] = [];
  const end = () => {
    if (run.length > 1) runs.push(run);
    run = [];
  };
  found.hz.forEach((hz, i) => {
    const x = xOfSource(clip, i * found.framePeriod, pxPerSecond);
    if (!(hz > 0) || x < 0 || x > width) return end();
    run.push({ x, pitch: midiOf(hz) + clip.pitch + shiftAt(edits, i * found.framePeriod) + fix[i] });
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

/** A scale to tune to: its root (0 = C … 11 = B) and the semitones above the root in it.
 *  Chromatic: every semitone. */
export type Scale = { name: string; root: number; steps: number[] };

export const SCALE_KINDS: { name: string; steps: number[] }[] = [
  { name: "Major", steps: [0, 2, 4, 5, 7, 9, 11] },
  { name: "Minor", steps: [0, 2, 3, 5, 7, 8, 10] },
  { name: "Harmonic minor", steps: [0, 2, 3, 5, 7, 8, 11] },
  { name: "Major pentatonic", steps: [0, 2, 4, 7, 9] },
  { name: "Minor pentatonic", steps: [0, 3, 5, 7, 10] },
];
export const CHROMATIC: Scale = { name: "Chromatic", root: 0, steps: [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11] };
export const KEY_NAMES = ["C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"];

/** The scale of a song's key (the engine's daw/SongKey): Chromatic when it has none, or one this
 *  view doesn't know. */
export function scaleOfKey(key: { root: number; scale: string } | null | undefined): Scale {
  const kind = key ? SCALE_KINDS.find((k) => k.name === key.scale) : undefined;
  return key && kind ? { name: kind.name, root: key.root, steps: kind.steps } : CHROMATIC;
}

/** Whether the semitone `midi` (a whole note number) is in the scale. */
export const inScale = (scale: Scale, midi: number) => scale.steps.includes((((midi - scale.root) % 12) + 12) % 12);

/** The note of the scale nearest `pitch` (a whole MIDI number; the lower one when two are as near). */
export function nearestInScale(scale: Scale, pitch: number) {
  let best = Math.round(pitch);
  let distance = Infinity;
  for (let n = Math.floor(pitch) - 6; n <= Math.ceil(pitch) + 6; n++)
    if (inScale(scale, n) && Math.abs(n - pitch) < distance - 1e-9) {
      best = n;
      distance = Math.abs(n - pitch);
    }
  return best;
}

/** The shift that tunes a note now sounding at `heard + shift` to the scale's nearest note, by
 *  `amount` (1 = all the way; 0.5 = halfway there). Kept as finely as a drag keeps it, so a note
 *  dragged onto a semitone is already in tune (its shift doesn't change). */
export function tunedShift(scale: Scale, heard: number, shift: number, amount = 1) {
  const now = heard + shift;
  const next = shift + (nearestInScale(scale, now) - now) * amount;
  return Math.max(-24, Math.min(24, Math.round(next * 1000) / 1000));
}
