// The knobs of Label's own effects: which parameters, what they are called here, how they read and
// where a double-click takes them. An effect that isn't here has one slider for each parameter.
import { db, gainDb, hz, ms, plain, ratio, ratios, reversed, type Scale, semitones, share, signedShare, slowHz } from "./scales.ts";
import { percent, seconds } from "../../synth/format.ts";

export type KnobSpec = { id: string; name: string; format: (value: number) => string; normal: number; scale: Scale };

const knob = (id: string, name: string, format: (value: number) => string, normal: number, scale: Scale = plain): KnobSpec => ({ id, name, format, normal, scale });

/** Silent at -60 dB. */
const quietDb = (v: number) => (v <= -59.95 ? "−∞" : db(v));

export const KNOBS: Record<string, KnobSpec[]> = {
  labelCompressor: [
    knob("threshold", "Threshold", db, -18),
    knob("ratio", "Ratio", (v) => `${v.toFixed(v < 9.95 ? 1 : 0)} : 1`, 4),
    knob("knee", "Knee", (v) => `${v.toFixed(1)} dB`, 6),
    knob("attack", "Attack", ms, 10),
    knob("release", "Release", ms, 120),
    knob("output", "Makeup", db, 0),
    knob("lowCut", "Low cut", (v) => (v < 20.5 ? "—" : hz(v)), 20),
    knob("mix", "Mix", share, 1),
    knob("keyGain", "Key gain", db, 0),
  ],
  // Tracktion's, which songs from before Label's own compressor have.
  compressor: [
    knob("threshold", "Threshold", gainDb, 10 ** (-6 / 20), ratios),
    knob("ratio", "Ratio", ratio, 0.5, reversed),
    knob("attack", "Attack", ms, 100, ratios),
    knob("release", "Release", ms, 100, ratios),
    knob("output gain", "Output", db, 0),
    knob("input gain", "Key gain", db, 0),
  ],
  labelLimiter: [knob("ceiling", "Ceiling", db, -1), knob("release", "Release", ms, 120, ratios)],
  labelGate: [
    knob("threshold", "Threshold", db, -40),
    knob("range", "Range", db, -80),
    knob("attack", "Attack", ms, 1),
    knob("hold", "Hold", ms, 50),
    knob("release", "Release", ms, 100),
  ],
  labelDeEsser: [knob("frequency", "Frequency", hz, 6000), knob("threshold", "Threshold", db, -24), knob("range", "Range", db, -12)],
  labelSaturation: [knob("drive", "Drive", db, 6), knob("output", "Output", db, 0)],
  labelChorus: [
    knob("rate", "Rate", slowHz, 0.8),
    knob("depth", "Depth", share, 0.3),
    knob("delay", "Delay", ms, 7),
    knob("feedback", "Feedback", signedShare, 0),
    knob("width", "Width", share, 0.5),
    knob("mix", "Mix", share, 0.5),
  ],
  labelPhaser: [
    knob("rate", "Rate", slowHz, 0.5),
    knob("depth", "Depth", share, 0.6),
    knob("centre", "Centre", hz, 1000),
    knob("feedback", "Feedback", signedShare, 0.4),
    knob("mix", "Mix", share, 0.5),
  ],
  reverb: [
    knob("room size", "Size", share, 0.3),
    knob("damping", "Damping", share, 0.5),
    knob("width", "Width", share, 1),
    // Its levels are three times and twice these numbers (Tracktion's reverb).
    knob("wet level", "Wet", (v) => gainDb(v * 3), 1 / 3),
    knob("dry level", "Dry", (v) => gainDb(v * 2), 0.5),
  ],
  labelDelay: [
    knob("time", "Time", ms, 350),
    knob("feedback", "Feedback", share, 0.4),
    knob("lowCut", "Low cut", (v) => (v < 20.5 ? "—" : hz(v)), 150),
    knob("highCut", "High cut", (v) => (v > 19950 ? "—" : hz(v)), 6000),
    knob("mix", "Mix", share, 0.25),
  ],
  labelFilter: [knob("cutoff", "Cutoff", hz, 2000, ratios), knob("resonance", "Resonance", share, 0)],
  // Tracktion's, which songs from before Label's own delay and filter have.
  delay: [knob("feedback", "Feedback", (v) => (v <= -29.9 ? "−∞" : db(v)), -6), knob("mix proportion", "Mix", share, 0.3)],
  lowpass: [knob("frequency", "Cutoff", hz, 4000, ratios)],
  pitchShifter: [knob("semitones up", "Pitch", semitones, 0)],
  // The instruments' (the drum pads' whole kit, the sampler), under what else their panels have.
  labelDrums: [knob("level", "Level", quietDb, 0), knob("tune", "Tune", semitones, 0)],
  // The Japanese ones: strings (koto, shamisen, biwa) and flutes (shakuhachi, shinobue).
  labelPlucked: [knob("level", "Level", quietDb, 0), knob("buzz", "Buzz", share, 0.5), knob("ring", "Ring", share, 0.5), knob("room", "Room", share, 0.35)],
  labelFlute: [knob("level", "Level", quietDb, 0), knob("breath", "Breath", share, 0.5), knob("vibrato", "Vibrato", share, 0.5), knob("room", "Room", share, 0.45)],
  labelSampler: [
    knob("level", "Level", quietDb, 0),
    knob("tune", "Tune", semitones, 0),
    knob("attack", "Attack", seconds, 0),
    knob("decay", "Decay", seconds, 1),
    knob("sustain", "Sustain", percent, 100),
    knob("release", "Release", seconds, 0.1),
  ],
};

/** The delay's note lengths, by the engine's numbers (engine/dsp/Delay). */
export const DELAY_NOTES = ["1/32", "1/16 triplet", "1/16", "1/8 triplet", "1/16 dotted", "1/8", "1/4 triplet", "1/8 dotted", "1/4", "1/4 dotted", "1/2", "1/2 dotted", "1/1"];

/** The filter's kinds, by the engine's numbers (engine/dsp/Filter). */
export const FILTER_KINDS = ["Low-pass", "High-pass", "Band-pass", "Notch"];

/** Those that turn the sound down, and show how far. */
export const REDUCES = new Set(["labelCompressor", "labelLimiter", "labelGate", "labelDeEsser"]);

/** The EQ's bands: what each does to the sound, and its parameters. */
export const EQ_BANDS = [
  { id: "low", name: "Low shelf", kind: "low", params: ["Low-pass freq", "Low-pass gain", "Low-pass Q"], normal: [80, 0, 0.5] },
  { id: "mid1", name: "Band 1", kind: "peak", params: ["Mid freq 1", "Mid gain 1", "Mid Q 1"], normal: [3000, 0, 0.5] },
  { id: "mid2", name: "Band 2", kind: "peak", params: ["Mid freq 2", "Mid gain 2", "Mid Q 2"], normal: [5000, 0, 0.5] },
  { id: "high", name: "High shelf", kind: "high", params: ["High-pass freq", "High-pass gain", "High-pass Q"], normal: [17000, 0, 0.5] },
] as const;
