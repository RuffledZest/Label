/** Where a slider's filled part starts and ends, 0..1 along its track, from its origin (default:
    its least value) to its value. */
export function fillOf(value: number, min: number, max: number, origin = min): [number, number] {
  const at = (v: number) => (max > min ? Math.min(1, Math.max(0, (v - min) / (max - min))) : 0);
  const a = at(origin), b = at(value);
  return a < b ? [a, b] : [b, a];
}

const SWEEP = 270;

/** A knob's angle in degrees at a place 0..1 along its sweep; 0 is straight up. */
export const angleAt = (place: number) => (place - 0.5) * SWEEP;

/** The arc of a circle (centre 16, 16) between two such places, as an SVG path; "" if too short to see. */
export function arcPath(from: number, to: number, radius: number): string {
  if (to - from < 0.004) return "";
  const point = (place: number) => {
    const a = ((angleAt(place) - 90) * Math.PI) / 180;
    return `${(16 + radius * Math.cos(a)).toFixed(2)} ${(16 + radius * Math.sin(a)).toFixed(2)}`;
  };
  return `M${point(from)}A${radius} ${radius} 0 ${(to - from) * SWEEP > 180 ? 1 : 0} 1 ${point(to)}`;
}

/** The value after dragging a knob by some pixels (up or right turns it up): 160 px is its whole
    range, or 800 with Shift for a finer hand. */
export function turned(value: number, pixels: number, min: number, max: number, fine: boolean): number {
  return Math.min(max, Math.max(min, value + (pixels / (fine ? 800 : 160)) * (max - min)));
}
