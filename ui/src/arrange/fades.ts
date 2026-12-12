// Fade and gain maths for audio clips (arranging step 1), kept apart from the components so
// tests/ui can check it with plain Node.
import type { FadeCurve } from "../bridge/protocol";

/** The gain at a point along a fade (alpha 0..1), as the engine (Tracktion's AudioFadeCurve) computes it. */
export function fadeGain(curve: FadeCurve, alpha: number) {
  const a = Math.min(1, Math.max(0, alpha));
  const q = (a * Math.PI) / 2;
  switch (curve) {
    case "convex":
      return Math.sin(q);
    case "concave":
      return 1 - Math.cos(q);
    case "s":
      return (1 - a) * (1 - Math.cos(q)) + a * Math.sin(q);
    default:
      return a;
  }
}

/** "+2.5 dB", "0.0 dB", "-12.0 dB". */
export function formatDb(db: number) {
  const tenths = Math.round(db * 10) / 10;
  return `${tenths > 0 ? "+" : ""}${(tenths === 0 ? 0 : tenths).toFixed(1)} dB`;
}

export const MIN_GAIN = -60;
export const MAX_GAIN = 24;

/** A clip gain to a tenth of a dB, inside what the slider offers. */
export const clampGain = (db: number) => Math.min(MAX_GAIN, Math.max(MIN_GAIN, Math.round(db * 10) / 10));
