type Range = { min: number; max: number; skew?: number | null };

/** Where a value is on its slider, 0 to 1, and back. A skew below 1 gives the low values more room. */
export const toSlider = ({ min, max, skew }: Range, value: number) => (max > min ? Math.max(0, (value - min) / (max - min)) ** (skew ?? 1) : 0);
export const fromSlider = ({ min, max, skew }: Range, at: number) => min + (max - min) * at ** (1 / (skew ?? 1));
