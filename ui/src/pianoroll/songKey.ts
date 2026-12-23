import { inScale, type Scale } from "../pitch/pitch.ts";

/** Notes kept in the song's key. No React here: tests/ui/songKey.test.ts. */

export const hasKey = (scale: Scale) => scale.steps.length < 12;

const clamped = (pitch: number) => Math.max(0, Math.min(127, pitch));

/** The key's note `steps` up (or down) from this one. From a note outside the key the first step
    goes to the next one in it. At the end of the keyboard it stops on the last. */
export function stepInKey(scale: Scale, pitch: number, steps: number): number {
  const way = Math.sign(steps);
  let at = pitch;
  for (let left = Math.abs(steps); left > 0; left--) {
    let next = at + way;
    while (next >= 0 && next <= 127 && !inScale(scale, next)) next += way;
    if (next < 0 || next > 127) break;
    at = next;
  }
  return at;
}

/** How far a drag of `semitones` from `lead` goes, in steps of the key: to the key's note nearest
    the pointer. 0 while the note's own row is the nearest. */
export function stepsOfDrag(scale: Scale, lead: number, semitones: number): number {
  const target = clamped(lead + semitones), way = Math.sign(semitones);
  if (!way) return 0;
  let steps = 0, at = lead;
  for (;;) {
    const next = stepInKey(scale, at, way);
    if (next === at || Math.abs(next - target) >= Math.abs(at - target)) return steps;
    at = next;
    steps += way;
  }
}
