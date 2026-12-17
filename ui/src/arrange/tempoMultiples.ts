/**
 * A detected tempo is often a simple multiple of the real one: half or double (it heard every
 * other beat, or the off-beats), or two thirds or three halves (a beat at 160 BPM heard as
 * 106.67). Buttons next to a tempo step it by these; the steps chain (÷2 then ×3/2 is ×3/4).
 */
export const TEMPO_MULTIPLES = [
  { label: "÷2", name: "Halve", factor: 1 / 2 },
  { label: "×2", name: "Double", factor: 2 },
  { label: "×2/3", name: "Two thirds of", factor: 2 / 3 },
  { label: "×3/2", name: "One and a half times", factor: 3 / 2 },
] as const;

/** `bpm` stepped by `factor`, not rounded (round only to show it, so steps chain exactly), or null
 *  when that leaves the range from `min` to `max` BPM. The value itself is checked, not its
 *  rounding: it is what gets sent (400.002 shows as 400 but is past it). */
export function stepTempo(bpm: number, factor: number, min: number, max: number): number | null {
  const next = bpm * factor;
  return next >= min - 1e-9 && next <= max + 1e-9 ? next : null;
}
