// The rows of a drum kit's clip: its pads, one row each, and not the whole keyboard, as a note without a
// drum makes no sound. A note outside them that is there already (an imported file, a kit that changed)
// keeps its row, so it can be seen, moved to a drum or removed.

/** The keyboard's rows, lowest and highest. */
export const KEYBOARD: readonly [number, number] = [0, 127];

/** The lowest and highest row to show: the pads', and any the clip's notes are on. */
export function kitRows(pads: readonly { note: number }[], notes: readonly { pitch: number }[]): [number, number] {
  const all = [...pads.map((p) => p.note), ...notes.map((n) => n.pitch)];
  return all.length ? [Math.min(...all), Math.max(...all)] : [...KEYBOARD];
}

/** How far notes moved by `by` rows go in a kit: all by the same, and no hit off its last drum. Notes on
    rows without a drum don't hold the others back; they stay on the keyboard. */
export function kitShift(pads: readonly { note: number }[], pitches: readonly number[], by: number): number {
  const drums = new Set(pads.map((p) => p.note));
  const low = Math.min(...drums), high = Math.max(...drums);
  let shift = by;
  for (const p of pitches) {
    const [from, to] = drums.has(p) ? [low, high] : KEYBOARD;
    shift = Math.max(from - p, Math.min(to - p, shift));
  }
  return shift || 0; // never -0
}
