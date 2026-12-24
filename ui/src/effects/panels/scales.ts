// How a parameter's value goes along its knob, where the engine's own range isn't what a hand
// expects: a frequency by octaves, a level by decibels.
import type { PluginParam } from "../../bridge/protocol";
import { fromSlider, toSlider } from "../../mixer/skew.ts";

/** A value's place on its knob, 0 to 1, and back. */
export type Scale = { at: (p: PluginParam, value: number) => number; value: (p: PluginParam, at: number) => number };

const within = (v: number, min: number, max: number) => Math.min(max, Math.max(min, v));

/** The engine's range as it is (with its skew). */
export const plain: Scale = { at: toSlider, value: fromSlider };

/** Each part of a turn multiplies the value: octaves of frequency, or decibels of a gain. */
export const ratios: Scale = {
  at: (p, v) => Math.log(within(v, p.min, p.max) / p.min) / Math.log(p.max / p.min),
  value: (p, at) => within(p.min * (p.max / p.min) ** at, p.min, p.max),
};

/** Turned the other way round: the compressor keeps 1 / ratio, and turned up means more. */
export const reversed: Scale = { at: (p, v) => 1 - toSlider(p, v), value: (p, at) => fromSlider(p, 1 - at) };

export const toDb = (gain: number) => 20 * Math.log10(Math.max(1e-6, gain));
export const db = (v: number) => (v <= -99.5 ? "−∞" : `${v > 0.049 ? "+" : ""}${v.toFixed(1)} dB`.replace("-", "−").replace("−0.0", "0.0"));
export const gainDb = (v: number) => db(v < 1e-4 ? -100 : toDb(v));
export const hz = (v: number) => (v < 999.5 ? `${Math.round(v)} Hz` : `${(v / 1000).toFixed(v < 9950 ? 2 : 1)} kHz`);
export const slowHz = (v: number) => `${v.toFixed(2)} Hz`;
export const ms = (v: number) => (v < 999.5 ? `${v.toFixed(v < 9.95 ? 1 : 0)} ms` : `${(v / 1000).toFixed(2)} s`);
export const ratio = (v: number) => (v < 0.0105 ? "∞ : 1" : `${(1 / v).toFixed(1 / v < 9.95 ? 1 : 0)} : 1`);
export const share = (v: number) => `${Math.round(v * 100)}%`;
export const signedShare = (v: number) => `${v > 0.004 ? "+" : ""}${Math.round(v * 100)}%`.replace("-0%", "0%");
export const semitones = (v: number) => `${v > 0.004 ? "+" : ""}${v.toFixed(Math.abs(v - Math.round(v)) < 0.005 ? 0 : 2)} st`;
