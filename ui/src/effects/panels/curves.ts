// What the EQ and the compressor do to a sound, as drawn in their panels. The filters are the
// engine's own formulas (JUCE's IIRCoefficients), so the line is what is heard.
import { toDb } from "./scales.ts";

export type Band = { kind: "low" | "peak" | "high"; freq: number; gain: number; q: number };

/** A band's gain in dB at a frequency. */
export function bandDb({ kind, freq, gain, q }: Band, f: number, sampleRate: number): number {
  if (gain === 0) return 0; // the engine leaves such a band out
  const A = 10 ** (gain / 40), w = (2 * Math.PI * Math.min(freq, sampleRate * 0.499)) / sampleRate, cos = Math.cos(w);
  let b: number[], a: number[];

  if (kind === "peak") {
    const alpha = (0.5 * Math.sin(w)) / q;
    b = [1 + alpha * A, -2 * cos, 1 - alpha * A];
    a = [1 + alpha / A, -2 * cos, 1 - alpha / A];
  } else {
    const s = kind === "low" ? 1 : -1; // a high shelf is a low one mirrored
    const beta = (Math.sin(w) * Math.sqrt(A)) / q, less = A - 1, more = A + 1, c = s * less * cos;
    b = [A * (more - c + beta), s * 2 * A * (less - s * more * cos), A * (more - c - beta)];
    a = [more + c + beta, s * -2 * (less + s * more * cos), more + c - beta];
  }

  const z = (2 * Math.PI * f) / sampleRate;
  const size = ([c0, c1, c2]: number[]) => Math.hypot(c0 + c1 * Math.cos(z) + c2 * Math.cos(2 * z), c1 * Math.sin(z) + c2 * Math.sin(2 * z));
  return toDb(size(b) / size(a));
}

/** The EQ's drawing: 20 Hz to 20 kHz by octaves across, 24 dB up and down. */
export const EQ = { width: 400, height: 150, min: 20, max: 20000, db: 24 };

export const eqX = (f: number) => (EQ.width * Math.log(f / EQ.min)) / Math.log(EQ.max / EQ.min);
export const eqFreq = (x: number) => EQ.min * (EQ.max / EQ.min) ** (x / EQ.width);
export const eqY = (gain: number) => (EQ.height / 2) * (1 - gain / EQ.db);
export const eqGain = (y: number) => EQ.db * (1 - (2 * y) / EQ.height);

export function eqPath(bands: Band[], sampleRate: number): string {
  const points: string[] = [];
  for (let x = 0; x <= EQ.width; x += 2) {
    const f = eqFreq(x);
    // Above what the sound can hold there is nothing to draw differently: the last level goes on.
    const at = Math.min(f, sampleRate * 0.49);
    points.push(`${x} ${eqY(bands.reduce((sum, b) => sum + bandDb(b, at, sampleRate), 0)).toFixed(1)}`);
  }
  return `M${points.join("L")}`;
}

/** The compressor's drawing: the level that goes in across, what comes out up, both in dB. */
export const LEVELS = { size: 132, min: -48 };

/** What comes out for a steady level in, in dB. `threshold` is a gain and `slope` is 1 / ratio, which
    the engine applies to the level itself, not to its decibels: the line bends. */
export function compressedDb(level: number, threshold: number, slope: number, outputDb: number): number {
  const x = 10 ** (level / 20);
  return toDb(x > threshold ? threshold + (x - threshold) * slope : x) + outputDb;
}

const place = (db: number) => (LEVELS.size * (db - LEVELS.min)) / -LEVELS.min;
export const levelX = place;
export const levelY = (db: number) => LEVELS.size - place(db);

export function levelPath(threshold: number, slope: number, outputDb: number): string {
  const points: string[] = [];
  for (let level = LEVELS.min; level <= 0; level += 1) points.push(`${levelX(level).toFixed(1)} ${levelY(compressedDb(level, threshold, slope, outputDb)).toFixed(1)}`);
  return `M${points.join("L")}`;
}
