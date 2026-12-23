/** What the Export window remembers for next time, and what it offers. No React here:
    tests/ui/exportOptions.test.ts. */
import { TARGETS } from "./loudness.ts";

export type Format = "wav" | "flac" | "mp3";

export type ExportOptions = {
  format: Format;
  bitDepth: number;
  mp3Kbps: number;
  sampleRate: number;
  mono: boolean;
  /** Seconds after the last clip (when the song has no end marker). */
  tail: number;
  /** A loudness target's id, or "none". */
  target: string;
};

export const RATES = [44100, 48000, 88200, 96000];
/** MP3 tops out at 48 kHz. */
export const MP3_RATES = [44100, 48000];
export const MP3_KBPS = [128, 160, 192, 224, 256, 320];
export const TAILS = [0, 1, 3, 5, 10, 20];
const FORMATS = ["wav", "flac", "mp3"];

/** The options to start with: the last export's where they still make sense, else the usual ones.
    `saved` is whatever Label's settings hold. */
export function startOptions(saved: unknown, deviceRate: number | null): ExportOptions {
  const s = (saved && typeof saved === "object" ? saved : {}) as Record<string, unknown>;
  const one = <T>(value: unknown, allowed: readonly T[], usual: T) => (allowed.includes(value as T) ? (value as T) : usual);
  const format = one(s.format, FORMATS, "wav") as Format;
  const rates = format === "mp3" ? MP3_RATES : RATES;
  return {
    format,
    bitDepth: one(s.bitDepth, format === "flac" ? [16, 24] : [16, 24, 32], 24),
    mp3Kbps: one(s.mp3Kbps, MP3_KBPS, 320),
    sampleRate: one(s.sampleRate, rates, one(deviceRate, rates, 48000)),
    mono: s.mono === true,
    tail: one(s.tail, TAILS, 3),
    target: one(s.target, ["none", ...TARGETS.map((x) => x.id)], "none"),
  };
}
