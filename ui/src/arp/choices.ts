// The arpeggiator's lists, by the engine's numbers (engine/dsp/Arpeggiator).

/** Its orders, with a small picture of each: notes from left to right (28 wide, 18 high). */
export const ORDERS: { name: string; dots: [number, number][] }[] = [
  { name: "Up", dots: [[2, 13], [8.5, 9], [15, 5], [21.5, 1]] },
  { name: "Down", dots: [[2, 1], [8.5, 5], [15, 9], [21.5, 13]] },
  { name: "Up and down", dots: [[1, 13], [6.5, 7], [12, 1], [17.5, 7], [23, 13]] },
  { name: "As played", dots: [[2, 5], [8.5, 13], [15, 1], [21.5, 9]] },
  { name: "Random", dots: [[1, 9], [6.5, 1], [12, 13], [17.5, 13], [23, 5]] },
  { name: "Chord", dots: [[5, 2], [5, 7.5], [5, 13], [19, 2], [19, 7.5], [19, 13]] },
];

/** Its rates, slowest first. */
export const RATES = ["1/2", "1/4", "1/4 triplet", "1/8", "1/8 triplet", "1/16", "1/16 triplet", "1/32"];
