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

/** The spectrum behind the EQ's curve, from the bottom (this many dB down) to the top (0). Tilted 3 dB an
    octave around 1 kHz, so music, whose highs are quieter than they sound, doesn't look like only bass. */
export const SPECTRUM = { range: 84, tilt: 3 };

/** The outline of the spectrum's bands, closed along the bottom; "" when there are none. */
export function spectrumPath(levels: number[]): string {
  if (!levels.length) return "";
  const points = levels.map((level, i) => {
    const x = (EQ.width * (i + 0.5)) / levels.length;
    const db = level + SPECTRUM.tilt * Math.log2(eqFreq(x) / 1000);
    return `${x.toFixed(1)} ${Math.min(EQ.height, Math.max(0, (EQ.height * -db) / SPECTRUM.range)).toFixed(1)}`;
  });
  return `M0 ${EQ.height}L${points.join("L")}L${EQ.width} ${EQ.height}Z`;
}

/** What shows after `seconds`: up at once, down no faster than `fall` dB a second. No new levels: it falls. */
export function settle(shown: number[], now: number[], seconds: number, fall = 40): number[] {
  if (!shown.length) return now;
  return shown.map((level, i) => Math.max(now[i] ?? -120, level - fall * seconds));
}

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

/** What the filter does to a frequency, in dB (engine/dsp/Filter): one stage, or two for 24 dB. */
export function filterDb(f: number, { kind, cutoff, resonance, steep }: { kind: number; cutoff: number; resonance: number; steep: boolean }, sampleRate: number): number {
  const warped = (hz: number) => Math.tan((Math.PI * Math.min(hz, sampleRate * 0.49)) / sampleRate);
  const w = warped(f) / warped(cutoff);
  const stage = (k: number) => {
    const through = [1, w * w, k * w, Math.abs(1 - w * w)][kind];
    return toDb(through / Math.hypot(1 - w * w, k * w));
  };
  const sharper = 16 ** -resonance;
  return steep ? stage(0.76536686 * sharper) + stage(1.84775907) : stage(Math.SQRT2 * sharper);
}

/** The filter's drawing has more room below: it mostly takes away. */
export const FILTER = { top: 26, bottom: -50 };
export const filterY = (db: number) => (EQ.height * (FILTER.top - Math.max(FILTER.bottom - 5, db))) / (FILTER.top - FILTER.bottom);

export function filterPath(filter: Parameters<typeof filterDb>[1], sampleRate: number): string {
  const points: string[] = [];
  for (let x = 0; x <= EQ.width; x += 2) points.push(`${x} ${filterY(filterDb(eqFreq(x), filter, sampleRate)).toFixed(1)}`);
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

/** Label's own compressor (engine/dsp/Compressor): in decibels, with a knee, and Mix letting some of
    the untouched sound through. */
export type Compression = { threshold: number; ratio: number; knee: number; output: number; mix: number };

export function ownCompressedDb(level: number, { threshold, ratio, knee, output, mix }: Compression): number {
  const over = level - threshold, slope = 1 / ratio - 1;
  const down = 2 * over <= -knee ? 0 : 2 * over < knee ? (slope * (over + knee / 2) ** 2) / (2 * knee) : slope * over;
  return level + toDb(1 + mix * (10 ** ((down + output) / 20) - 1));
}

const place = (db: number) => (LEVELS.size * (db - LEVELS.min)) / -LEVELS.min;
export const levelX = place;
export const levelY = (db: number) => LEVELS.size - place(db);

export function levelPath(out: (level: number) => number): string {
  const points: string[] = [];
  for (let level = LEVELS.min; level <= 0; level += 1) points.push(`${levelX(level).toFixed(1)} ${levelY(out(level)).toFixed(1)}`);
  return `M${points.join("L")}`;
}
