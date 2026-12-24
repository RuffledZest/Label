// What the synth panel's lists offer, by the engine's numbers (engine/daw/SynthSound).

/** A wave, its name and one turn of it, drawn 0 to 20 by 0 to 12. */
export const WAVES = [
  { id: 1, name: "Sine", path: "M2 6C4-.6 8-.6 10 6s6 6.6 8 0" },
  { id: 4, name: "Triangle", path: "M2 6l4-5 8 10 4-5" },
  { id: 3, name: "Saw", path: "M2 6l8-5v10l8-5" },
  { id: 2, name: "Square", path: "M2 6V1h8v10h8V6" },
  { id: 5, name: "Noise", path: "M2 7l2-4 2 6 2-8 2 9 2-7 2 6 2-5 2 3" },
];
export const SQUARE = 2;

export const FILTERS = ["Off", "Low-pass", "High-pass", "Band-pass", "Notch"];

/** The delay's time in beats. */
export const DELAYS = [
  { beats: 0.25, name: "1/16" },
  { beats: 0.5, name: "1/8" },
  { beats: 0.75, name: "1/8 dotted" },
  { beats: 1, name: "1/4" },
  { beats: 1.5, name: "1/4 dotted" },
  { beats: 2, name: "1/2" },
];

export const POLY = 2;
export const MODES = [
  { id: POLY, name: "Poly", what: "Chords: every note sounds" },
  { id: 0, name: "Mono", what: "One note at a time, each with its own start" },
  { id: 1, name: "Legato", what: "One note at a time; joined notes slide without a new start" },
];
