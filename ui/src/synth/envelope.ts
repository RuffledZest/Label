// The synth's envelopes as drawn (SynthPanel): attack, decay, a held level and release, each time
// with as much width as its knob is turned, so short times are as easy to set as long ones.
import type { PluginParam } from "../bridge/protocol";
import { fromSlider, toSlider } from "../mixer/skew.ts";

export type EnvelopeParams = { attack: PluginParam; decay: PluginParam; sustain: PluginParam; release: PluginParam };
export type Stage = keyof EnvelopeParams;

/** The drawing's size; where it stands wider it is drawn wider, so its handles stay round. */
export const WIDTH = 200;
export const HEIGHT = 64;
const HOLD = 32; // the held part, which has no time of its own
const part = (width: number) => (width - HOLD) / 3; // the widest a stage gets
const TOP = 5; // room for a handle at the top and bottom
const BOTTOM = HEIGHT - 5;

export type Point = { x: number; y: number };

export function envelopePoints(p: EnvelopeParams, width = WIDTH): { start: Point; peak: Point; held: Point; let: Point; end: Point } {
  const y = BOTTOM - (BOTTOM - TOP) * toSlider(p.sustain, p.sustain.value);
  const most = part(width);
  const peak = { x: most * toSlider(p.attack, p.attack.value), y: TOP };
  const held = { x: peak.x + most * toSlider(p.decay, p.decay.value), y };
  const letGo = { x: held.x + HOLD, y };
  return { start: { x: 0, y: BOTTOM }, peak, held, let: letGo, end: { x: letGo.x + most * toSlider(p.release, p.release.value), y: BOTTOM } };
}

/** The line: straight up, then falling fast at first, as the sound does. */
export function envelopePath(p: EnvelopeParams, width = WIDTH): string {
  const { start, peak, held, let: letGo, end } = envelopePoints(p, width);
  const n = (v: number) => v.toFixed(1);
  const fall = (from: Point, to: Point) => `Q${n(from.x + (to.x - from.x) * 0.25)} ${n(to.y + (from.y - to.y) * 0.25)} ${n(to.x)} ${n(to.y)}`;
  return `M${n(start.x)} ${n(start.y)}L${n(peak.x)} ${n(peak.y)}${fall(peak, held)}L${n(letGo.x)} ${n(letGo.y)}${fall(letGo, end)}`;
}

/** Where each stage is taken hold of. */
export function handles(p: EnvelopeParams, width = WIDTH): { stage: Stage; at: Point }[] {
  const { peak, held, let: letGo, end } = envelopePoints(p, width);
  return [
    { stage: "attack", at: peak },
    { stage: "decay", at: held },
    { stage: "sustain", at: { x: (held.x + letGo.x) / 2, y: held.y } },
    { stage: "release", at: end },
  ];
}

/** A stage's value after its handle, at `from` when taken, moved by dx, dy (in the drawing's units). */
export function dragged(param: PluginParam, stage: Stage, from: number, dx: number, dy: number, width = WIDTH): number {
  const at = toSlider(param, from) + (stage === "sustain" ? -dy / (BOTTOM - TOP) : dx / part(width));
  return fromSlider(param, Math.min(1, Math.max(0, at)));
}
