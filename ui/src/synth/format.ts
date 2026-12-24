// The synth's values as its panel writes them.

export const semitones = (v: number) => `${v > 0 ? "+" : ""}${Math.round(v)} st`;
export const cents = (v: number) => `${v > 0.5 ? "+" : ""}${Math.round(v)} ct`;
export const percent = (v: number) => `${Math.round(v)}%`;
export const share = (v: number) => percent(v * 100);
/** A share that can be negative: the filter's envelope. */
export const signedShare = (v: number) => `${v > 0.004 ? "+" : ""}${Math.round(v * 100)}%`;
export const decibels = (v: number) => (v <= -99 ? "−∞" : v.toFixed(1));
export const seconds = (v: number) => (v < 0.0995 ? `${(v * 1000).toFixed(v < 0.00995 ? 1 : 0)} ms` : v < 0.9995 ? `${Math.round(v * 1000)} ms` : `${v.toFixed(v < 9.95 ? 2 : 1)} s`);
export const milliseconds = (v: number) => `${v < 9.95 ? v.toFixed(1) : Math.round(v)} ms`;
export const hertz = (v: number) => `${v.toFixed(v < 9.95 ? 1 : 0)} Hz`;
export const panned = (v: number) => (Math.abs(v) < 0.005 ? "C" : `${v < 0 ? "L" : "R"}${Math.round(Math.abs(v) * 100)}`);
/** The filter keeps its frequency as a note number (69: 440 Hz). */
export function noteHertz(note: number) {
  const f = 440 * 2 ** ((note - 69) / 12);
  return f < 999.5 ? `${Math.round(f)} Hz` : `${(f / 1000).toFixed(f < 9950 ? 1 : 0)} kHz`;
}
